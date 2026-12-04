#include "interpreter.hpp"
#include "primitives.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace st80 {
namespace {

enum class VariableSource { field, temporary, literal, literalVariable };

struct SpecialSelector {
    std::string_view spelling;
    std::size_t argumentCount;
    Primitive primitive = Primitive::none;
};

// Blue Book selectors 176 through 207. Missing fast routines use normal lookup.
constexpr std::array<SpecialSelector, 32> specialSelectors{{
    {"+", 1, Primitive::smallIntegerAdd},
    {"-", 1, Primitive::smallIntegerSubtract},
    {"<", 1, Primitive::smallIntegerLessThan},
    {">", 1, Primitive::smallIntegerGreaterThan},
    {"<=", 1},
    {">=", 1},
    {"=", 1, Primitive::smallIntegerEqual},
    {"~=", 1},
    {"*", 1, Primitive::smallIntegerMultiply},
    {"/", 1},
    {"\\\\", 1, Primitive::smallIntegerModulo},
    {"@", 1},
    {"bitShift:", 1},
    {"//", 1, Primitive::smallIntegerFloorDivide},
    {"bitAnd:", 1},
    {"bitOr:", 1},
    {"at:", 1},
    {"at:put:", 2},
    {"size", 0},
    {"next", 0},
    {"nextPut:", 1},
    {"atEnd", 0},
    {"==", 1, Primitive::objectIdentity},
    {"class", 0, Primitive::objectClass},
    {"blockCopy:", 1},
    {"value", 0},
    {"value:", 1},
    {"do:", 1},
    {"new", 0},
    {"new:", 1},
    {"x", 0},
    {"y", 0},
}};

bool inOpcodeRange(std::size_t opcode, Opcode start, std::size_t size) {
    const auto first = std::to_underlying(start);
    return opcode >= first && opcode < first + size;
}

// Slots shared by InstructionStream and ContextPart, then by each concrete context class.
enum ContextSlot : std::size_t { senderSlot, pcSlot, stackPointerSlot };
enum MethodContextSlot : std::size_t { methodSlot = 3, receiverSlot = 5, temporaryStart };
enum BlockContextSlot : std::size_t { argumentCountSlot = 3, startPcSlot, homeSlot };

struct ActiveFrame {
    ActiveFrame* sender;
    Oop method;
    Oop receiver;
    std::span<Oop> nativeTemporaries;
    std::size_t& pc;
    std::vector<Oop>& stack;
    Oop block;
    Oop home;
    Oop context;
    const TerminalInput* input;
};

void visitFrameRoots(const void* owner, const Heap::RootVisitor& visit) {
    const auto& frame = *static_cast<const ActiveFrame*>(owner);
    visit(frame.method);
    visit(frame.receiver);
    visit(frame.block);
    visit(frame.home);
    visit(frame.context);
    if (frame.input != nullptr) {
        visit(frame.input->smallIntegerClass);
        visit(frame.input->nilObject);
    }
    for (const auto object : frame.stack) {
        visit(object);
    }
    // Materialized contexts own the current temporary values.
    if (frame.context == Oop{}) {
        for (const auto object : frame.nativeTemporaries) {
            visit(object);
        }
    }
}

Oop materializeContext(Heap& heap, ActiveFrame& frame) {
    if (frame.context == Oop{}) {
        const auto klass = heap.findClass("MethodContext").value();
        frame.context = heap.instantiate(klass, frame.nativeTemporaries.size()).value();
        const auto slots = heap.fields(frame.context);
        std::ranges::copy(frame.nativeTemporaries, slots.begin() + temporaryStart);
        slots[methodSlot] = frame.method;
        slots[receiverSlot] = frame.receiver == Oop{} ? heap.nilObject() : frame.receiver;
    }

    const auto slots = heap.fields(frame.context);
    slots[senderSlot] = frame.sender ? materializeContext(heap, *frame.sender) : heap.nilObject();
    slots[pcSlot] = heap.newSmallIntegerFromSize(frame.pc + 1);
    slots[stackPointerSlot] = heap.newSmallIntegerFromSize(frame.nativeTemporaries.size() + frame.stack.size());
    return frame.context;
}

struct NonLocalReturn {
    Oop home;
    Oop result;
};

Oop executeMethod(const Heap& heap, Heap* allocationHeap, const TerminalInput* input,
                  std::ostream* output, Oop method, Oop receiver,
                  std::span<const Oop> arguments, ActiveFrame* sender = nullptr, Oop block = {}) {
    const auto code = heap.bytecodes(method);
    const auto literals = heap.literals(method);

    // The temporary frame begins with the arguments, followed by nil-initialized local slots.
    const auto tempCount = block == Oop{} ? std::max(arguments.size(), heap.temporaryCount(method)) : 0;
    std::vector<Oop> temporaries(tempCount, heap.nilObject());

    // Each invocation has its own operand stack. The program counter points to the next byte.
    std::vector<Oop> stack;
    std::size_t pc = 0;
    Oop home;
    if (block == Oop{}) {
        std::ranges::copy(arguments, temporaries.begin());
    } else {
        const auto slots = heap.fields(block);
        home = slots[homeSlot];
        pc = static_cast<std::size_t>(heap.smallIntegerValue(slots[startPcSlot]) - 1);
        stack.assign(arguments.begin(), arguments.end());
    }
    ActiveFrame frame{sender, method, receiver, temporaries, pc, stack, block, home, block, input};
    // Native reentry can start an independent Smalltalk sender chain on the same heap.
    std::optional<Heap::RootScope> roots;
    if (allocationHeap != nullptr) {
        roots.emplace(*allocationHeap, &frame, visitFrameRoots);
    }
    struct ContextExit {
        Heap* heap;
        const ActiveFrame& frame;

        ~ContextExit() {
            if (frame.context != Oop{}) {
                const auto slots = heap->fields(frame.context);
                slots[senderSlot] = heap->nilObject();
                slots[pcSlot] = heap->nilObject();
            }
        }
    } contextExit{allocationHeap, frame};

    const auto temporarySlots = [&]() -> std::span<Oop> {
        const auto owner = frame.block == Oop{} ? frame.context : frame.home;
        if (owner == Oop{}) {
            return temporaries;
        }
        return allocationHeap->fields(owner).subspan(temporaryStart);
    };

    const auto returnFromMethod = [&](Oop value) -> Oop {
        if (frame.block == Oop{}) {
            return value;
        }
        for (auto enclosing = frame.sender; enclosing != nullptr; enclosing = enclosing->sender) {
            if (enclosing->block == Oop{} && enclosing->context == frame.home) {
                throw NonLocalReturn{frame.home, value};
            }
        }
        throw std::runtime_error("Cannot return from a block after its home method has returned");
    };

    const auto readByte = [&](const char* missingOperand) {
        if (pc == code.size()) {
            throw std::runtime_error(missingOperand);
        }
        return std::to_integer<std::size_t>(code[pc++]);
    };

    const auto atIndex = [](std::span<const Oop> values, std::size_t index, const char* invalidIndex) {
        if (index >= values.size()) {
            throw std::runtime_error(invalidIndex);
        }
        return values[index];
    };

    const auto constant = [&](std::size_t index) {
        Oop value;
        if (index <= 2) {
            value = heap.booleanObject(index == 1).value_or(Oop{});
        } else if (index == 3) {
            value = heap.nilObject();
        } else {
            value = heap.smallIntegerConstant(static_cast<std::int64_t>(index) - 5).value_or(Oop{});
        }
        if (value == Oop{}) {
            throw std::runtime_error("Bootstrap constant is unavailable");
        }
        return value;
    };

    const auto literal = [&](std::size_t index) {
        return atIndex(literals, index, "Literal index out of range");
    };

    const auto pushIndexed = [&](VariableSource source, std::size_t index) {
        if (source == VariableSource::field) {
            if (receiver == Oop{}) {
                throw std::runtime_error("PushField requires a receiver");
            }
            stack.push_back(atIndex(heap.fields(receiver), index, "Field index out of range"));
        } else if (source == VariableSource::temporary) {
            stack.push_back(atIndex(temporarySlots(), index, "Temporary index out of range"));
        } else if (source == VariableSource::literal) {
            stack.push_back(literal(index));
        } else {
            stack.push_back(atIndex(heap.fields(literal(index)), 1, "Literal variable requires an association value"));
        }
    };

    const auto storeIndexed = [&](VariableSource source, std::size_t index, bool pop) {
        auto slots = temporarySlots();
        const char* invalidIndex = "Temporary index out of range";
        if (source == VariableSource::field) {
            if (receiver == Oop{}) {
                throw std::runtime_error("StoreField requires a receiver");
            }
            if (allocationHeap == nullptr) {
                throw std::runtime_error("StoreField requires a mutable heap");
            }
            if (!heap.canStoreFields(receiver)) {
                throw std::runtime_error("StoreField requires a mutable receiver");
            }
            slots = allocationHeap->fields(receiver);
            invalidIndex = "Field index out of range";
        } else if (source == VariableSource::literalVariable) {
            if (allocationHeap == nullptr) {
                throw std::runtime_error("StoreLiteralVariable requires a mutable heap");
            }
            slots = allocationHeap->fields(literal(index));
            index = 1;
            invalidIndex = "Literal variable requires an association value";
        } else if (source == VariableSource::literal) {
            throw std::runtime_error(pop ? "Unsupported extended store and pop type" : "Unsupported extended store type");
        }
        if (index >= slots.size()) {
            throw std::runtime_error(invalidIndex);
        }
        if (stack.empty()) {
            throw std::runtime_error(source == VariableSource::temporary && pop
                ? "StoreAndPopTemporary requires a value on the stack"
                : "Store requires a value on the stack");
        }
        slots[index] = stack.back();
        if (pop) {
            stack.pop_back();
        }
    };

    const auto jumpForward = [&](std::size_t offset, const char* invalidTarget) {
        if (offset >= code.size() - pc) {
            throw std::runtime_error(invalidTarget);
        }
        pc += offset;
    };

    const auto conditionalJump = [&](bool jumpOnTrue, std::size_t offset) {
        const auto opcodeName = jumpOnTrue ? "JumpIfTrue" : "JumpIfFalse";
        if (stack.empty()) {
            throw std::runtime_error(std::string{opcodeName} + " requires a condition on the stack");
        }
        if (offset >= code.size() - pc) {
            throw std::runtime_error(std::string{opcodeName} + " target out of range");
        }
        const auto condition = stack.back();
        if (heap.booleanObject(jumpOnTrue) == condition) {
            pc += offset;
        } else if (heap.booleanObject(!jumpOnTrue) != condition) {
            throw std::runtime_error(std::string{opcodeName} + " requires a Boolean condition");
        }
        stack.pop_back();
    };

    const auto copyBlock = [&](Oop context, std::span<const Oop> args) -> std::optional<Oop> {
        // The compiler places an unconditional two-byte jump before the block body.
        if (allocationHeap == nullptr || context != frame.context || args.size() != 1 ||
            !heap.isSmallInteger(args.front()) || code.size() - pc <= 2) {
            return std::nullopt;
        }
        const auto jump = std::to_integer<unsigned>(code[pc]);
        if (jump < 0xA4 || jump > 0xA7) {
            return std::nullopt;
        }
        const auto displacement = ((jump - 0xA4) << 8) | std::to_integer<unsigned>(code[pc + 1]);
        const auto argc = heap.smallIntegerValue(args.front());
        if (displacement == 0 || displacement >= code.size() - pc - 2 || argc < 0 || argc > 31) {
            return std::nullopt;
        }
        const auto klass = heap.findClass("BlockContext").value();
        const auto blockContext = allocationHeap->instantiate(klass, 0).value();
        const auto slots = allocationHeap->fields(blockContext);
        slots[argumentCountSlot] = args.front();
        slots[startPcSlot] = allocationHeap->newSmallIntegerFromSize(pc + 3);
        slots[pcSlot] = slots[startPcSlot];
        slots[stackPointerSlot] = allocationHeap->newSmallIntegerFromSize(0);
        slots[homeSlot] = frame.block == Oop{} ? context : frame.home;
        return blockContext;
    };

    const auto evaluateBlock = [&](Oop blockContext, std::span<const Oop> args) -> std::optional<Oop> {
        if (allocationHeap == nullptr || heap.findClass("BlockContext") != heap.classOf(blockContext)) {
            return std::nullopt;
        }
        const auto slots = allocationHeap->fields(blockContext);
        const auto count = slots[argumentCountSlot];
        const auto blockHome = slots[homeSlot];
        const auto start = slots[startPcSlot];
        if (slots[senderSlot] != heap.nilObject() || !heap.isSmallInteger(count) ||
            heap.smallIntegerValue(count) != static_cast<std::int64_t>(args.size()) ||
            !heap.isSmallInteger(start) || blockHome == Oop{} ||
            heap.findClass("MethodContext") != heap.classOf(blockHome)) {
            return std::nullopt;
        }
        const auto homeFields = heap.fields(blockHome);
        const auto blockMethod = homeFields[methodSlot];
        const auto startPc = heap.smallIntegerValue(start);
        if (!heap.isCompiledMethod(blockMethod) ||
            startPc < 1 || std::cmp_greater(startPc, heap.bytecodes(blockMethod).size())) {
            return std::nullopt;
        }
        const auto activeSender = materializeContext(*allocationHeap, frame);
        slots[senderSlot] = activeSender;
        return executeMethod(heap, allocationHeap, input, output, blockMethod,
                             homeFields[receiverSlot], args, &frame, blockContext);
    };

    const auto send = [&](std::size_t argumentCount, Oop selector, bool toSuperclass = false,
                          Primitive fastPrimitive = Primitive::none) {
        if (stack.size() <= argumentCount) {
            if (argumentCount == 0) {
                throw std::runtime_error("SendUnary requires a receiver on the stack");
            }
            throw std::runtime_error(argumentCount == 1 ? "SendOne requires a receiver and an argument on the stack"
                : "Send requires a receiver and all arguments on the stack");
        }

        // At a send, the receiver is already on the stack immediately below its arguments.
        const auto receiverIndex = stack.size() - argumentCount - 1;
        const auto sendReceiver = stack[receiverIndex];
        auto sendArguments = std::span<const Oop>{stack}.last(argumentCount);
        if (fastPrimitive != Primitive::none) {
            const auto result = tryPrimitive(heap, allocationHeap, fastPrimitive, sendReceiver, sendArguments, input, output);
            if (result) {
                stack[receiverIndex] = *result;
                stack.resize(receiverIndex + 1);
                return;
            }
        }
        auto lookupClass = heap.classOf(sendReceiver);
        if (toSuperclass) {
            // The final literal variable binds the lexical class of the method that is sending.
            const auto association = heap.fields(literals.back());
            const auto methodClass = atIndex(association, 1, "Super send requires a method class association");
            if (!heap.isClass(methodClass)) {
                throw std::runtime_error("Super send requires a method class");
            }
            lookupClass = heap.superclassOf(methodClass);
        }
        auto target = heap.lookupMethod(lookupClass, selector);
        if (!target) {
            constexpr auto missingMessage = "Message not understood";
            const auto fallback = heap.findSymbol("doesNotUnderstand:");
            if (allocationHeap == nullptr || heap.nilObject() == Oop{} ||
                !fallback || selector == *fallback || !heap.isSymbol(selector)) {
                throw std::runtime_error(missingMessage);
            }
            // Restart lookup in the same class, including the lexical start of a super send.
            target = heap.lookupMethod(lookupClass, *fallback);
            if (!target) {
                throw std::runtime_error(missingMessage);
            }
            const auto arrayClass = heap.findClass("Array").value();
            const auto argumentArray = allocationHeap->instantiate(arrayClass, argumentCount).value();
            std::ranges::copy(sendArguments, allocationHeap->fields(argumentArray).begin());
            const auto messageClass = heap.findClass("Message").value();
            const auto message = allocationHeap->instantiate(messageClass).value();
            const auto fields = allocationHeap->fields(message);
            fields[0] = selector;
            fields[1] = argumentArray;

            stack.resize(receiverIndex + 2);
            stack.back() = message;
            sendArguments = std::span<const Oop>{stack}.last(1);
        }
        const auto primitive = static_cast<Primitive>(heap.primitiveNumber(*target));
        std::optional<Oop> result;
        if (primitive == Primitive::blockCopy) {
            result = copyBlock(sendReceiver, sendArguments);
        } else if (primitive == Primitive::blockValue) {
            result = evaluateBlock(sendReceiver, sendArguments);
        } else if (primitive == Primitive::blockValueWithArguments) {
            if (sendArguments.size() == 1 && heap.findClass("Array") == heap.classOf(sendArguments.front())) {
                result = evaluateBlock(sendReceiver, heap.fields(sendArguments.front()));
            }
        } else {
            result = tryPrimitive(heap, allocationHeap, primitive, sendReceiver,
                                  sendArguments, input, output, *target);
        }

        // The argument view borrows the caller's stack. Run the fallback before shrinking it.
        // Keeping the result in the receiver's slot preserves all older stack entries.
        stack[receiverIndex] = result ? *result
            : executeMethod(heap, allocationHeap, input, output, *target, sendReceiver, sendArguments, &frame);
        stack.resize(receiverIndex + 1);
    };

    try {
        while (pc < code.size()) {
            // The previous bytecode has published its result before this collection point.
            if (allocationHeap != nullptr) {
                allocationHeap->collectIfNeeded();
            }
            const auto opcode = std::to_integer<std::size_t>(code[pc++]);
            if (inOpcodeRange(opcode, Opcode::pushField, 16)) {
                pushIndexed(VariableSource::field, opcode & 0x0F);
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::pushTemporary, 16)) {
                pushIndexed(VariableSource::temporary, opcode & 0x0F);
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::pushLiteral, 32)) {
                pushIndexed(VariableSource::literal, opcode & 0x1F);
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::pushLiteralVariable, 32)) {
                pushIndexed(VariableSource::literalVariable, opcode & 0x1F);
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::storeAndPopField, 8)) {
                storeIndexed(VariableSource::field, opcode & 0x07, true);
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::storeAndPopTemporary, 8)) {
                storeIndexed(VariableSource::temporary, opcode & 0x07, true);
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::pushTrue, 7)) {
                stack.push_back(constant(opcode & 0x07));
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::returnTrue, 3)) {
                return returnFromMethod(constant(opcode & 0x03));
            }
            if (inOpcodeRange(opcode, Opcode::shortJump, 8)) {
                jumpForward((opcode & 0x07) + 1, "ShortJump target out of range");
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::jumpIfFalse, 8)) {
                conditionalJump(false, (opcode & 0x07) + 1);
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::longJump, 8)) {
                const auto low = readByte("LongJump requires a jump offset");
                // The Blue Book biases the high part of the displacement by four pages.
                constexpr std::size_t offsetBias = 4 * 256;
                const auto encodedOffset = ((opcode & 0x07) << 8) | low;
                if (encodedOffset < offsetBias) {
                    const auto distance = offsetBias - encodedOffset;
                    if (distance > pc) {
                        throw std::runtime_error("LongJump target out of range");
                    }
                    pc -= distance;
                } else {
                    jumpForward(encodedOffset - offsetBias, "LongJump target out of range");
                }
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::longJumpIfTrue, 8)) {
                const auto jumpOnTrue = opcode < std::to_underlying(Opcode::longJumpIfFalse);
                const auto low = readByte(jumpOnTrue ? "JumpIfTrue requires a jump offset" : "JumpIfFalse requires a jump offset");
                conditionalJump(jumpOnTrue, ((opcode & 0x03) << 8) | low);
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::sendArithmetic, specialSelectors.size())) {
                const auto& special = specialSelectors[opcode - std::to_underlying(Opcode::sendArithmetic)];
                send(special.argumentCount, heap.findSymbol(special.spelling).value_or(Oop{}), false, special.primitive);
                continue;
            }
            if (inOpcodeRange(opcode, Opcode::sendUnary, 48)) {
                send((opcode - std::to_underlying(Opcode::sendUnary)) >> 4, literal(opcode & 0x0F));
                continue;
            }

            switch (static_cast<Opcode>(opcode)) {
            case Opcode::pushReceiver:
                if (receiver == Oop{}) {
                    throw std::runtime_error("PushReceiver requires a receiver");
                }
                stack.push_back(receiver);
                break;
            case Opcode::returnReceiver:
                if (receiver == Oop{}) {
                    throw std::runtime_error("ReturnReceiver requires a receiver");
                }
                return returnFromMethod(receiver);
            case Opcode::extendedPush: {
                const auto descriptor = readByte("Extended push requires a descriptor");
                pushIndexed(static_cast<VariableSource>(descriptor >> 6), descriptor & 0x3F);
                break;
            }
            case Opcode::extendedStore:
            case Opcode::extendedStoreAndPop: {
                const auto pop = opcode == std::to_underlying(Opcode::extendedStoreAndPop);
                const auto descriptor = readByte(pop
                    ? "Extended store and pop requires a descriptor" : "Extended store requires a descriptor");
                storeIndexed(static_cast<VariableSource>(descriptor >> 6), descriptor & 0x3F, pop);
                break;
            }
            case Opcode::extendedSend:
            case Opcode::extendedSuperSend: {
                const auto descriptor = readByte("Send requires a descriptor");
                send(descriptor >> 5, literal(descriptor & 0x1F), opcode == std::to_underlying(Opcode::extendedSuperSend));
                break;
            }
            case Opcode::doubleExtendedSend:
            case Opcode::doubleExtendedSuperSend: {
                const auto argumentCount = readByte("Send requires an argument count");
                const auto selectorIndex = readByte("Send requires a selector index");
                send(argumentCount, literal(selectorIndex), opcode == std::to_underlying(Opcode::doubleExtendedSuperSend));
                break;
            }
            case Opcode::popTop:
                if (stack.empty()) {
                    throw std::runtime_error("PopTop requires a value on the stack");
                }
                stack.pop_back();
                break;
            case Opcode::duplicateTop: {
                if (stack.empty()) {
                    throw std::runtime_error("DuplicateTop requires a value on the stack");
                }
                const auto top = stack.back();
                stack.push_back(top);
                break;
            }
            case Opcode::pushActiveContext:
                if (allocationHeap == nullptr || !heap.findClass("MethodContext")) {
                    throw std::runtime_error("PushActiveContext requires a bootstrapped mutable heap");
                }
                stack.push_back(materializeContext(*allocationHeap, frame));
                break;
            case Opcode::returnBlockTop:
                if (block == Oop{} || stack.empty()) {
                    throw std::runtime_error("ReturnBlockTop requires a value in an active block");
                }
                return stack.back();
            case Opcode::returnTop:
                if (stack.empty()) {
                    throw std::runtime_error("ReturnTop requires a value on the stack");
                }
                return returnFromMethod(stack.back());
            default:
                throw std::runtime_error("Unknown opcode");
            }
        }

        throw std::runtime_error("Method ended without ReturnTop");
    } catch (const NonLocalReturn& returned) {
        if (block == Oop{} && frame.context == returned.home) {
            return returned.result;
        }
        throw;
    }
}

} // namespace

Oop executeMethod(Heap& heap, Oop method) {
    return executeMethod(heap, &heap, nullptr, nullptr, method, {}, {});
}

Oop executeMethod(const Heap& heap, Oop method) {
    return executeMethod(heap, nullptr, nullptr, nullptr, method, {}, {});
}

Oop executeMethod(Heap& heap, Oop method, const TerminalInput& input) {
    return executeMethod(heap, &heap, &input, nullptr, method, {}, {});
}

Oop executeMethod(Heap& heap, Oop method, std::ostream& output) {
    return executeMethod(heap, &heap, nullptr, &output, method, {}, {});
}

Oop executeMethod(Heap& heap, Oop method, const TerminalInput& input, std::ostream& output) {
    return executeMethod(heap, &heap, &input, &output, method, {}, {});
}

} // namespace st80
