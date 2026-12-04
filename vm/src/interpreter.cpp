#include "interpreter.hpp"
#include "primitives.hpp"

#include <algorithm>
#include <array>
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

Oop executeMethod(const Heap& heap, Heap* allocationHeap, const TerminalInput* input,
                  std::ostream* output, Oop method, Oop receiver,
                  std::span<const Oop> arguments) {
    const auto code = heap.bytecodes(method);
    const auto literals = heap.literals(method);

    // The temporary frame begins with the arguments, followed by nil-initialized local slots.
    std::vector<Oop> temporaries(std::max(arguments.size(), heap.temporaryCount(method)), heap.nilObject());
    std::ranges::copy(arguments, temporaries.begin());

    // Each invocation has its own operand stack. The program counter points to the next byte.
    std::vector<Oop> stack;
    std::size_t pc = 0;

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
            stack.push_back(atIndex(temporaries, index, "Temporary index out of range"));
        } else if (source == VariableSource::literal) {
            stack.push_back(literal(index));
        } else {
            stack.push_back(atIndex(heap.fields(literal(index)), 1, "Literal variable requires an association value"));
        }
    };

    const auto storeIndexed = [&](VariableSource source, std::size_t index, bool pop) {
        std::span<Oop> slots = temporaries;
        const char* invalidIndex = "Temporary index out of range";
        if (source == VariableSource::field) {
            if (receiver == Oop{}) {
                throw std::runtime_error("StoreField requires a receiver");
            }
            if (allocationHeap == nullptr) {
                throw std::runtime_error("StoreField requires a mutable heap");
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
        const auto sendArguments = std::span<const Oop>{stack}.last(argumentCount);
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
        const auto target = heap.lookupMethod(lookupClass, selector);
        if (!target) {
            throw std::runtime_error("Message not understood");
        }
        const auto primitive = static_cast<Primitive>(heap.primitiveNumber(*target));
        const auto result = tryPrimitive(heap, allocationHeap, primitive, sendReceiver,
                                         sendArguments, input, output, *target);

        // The argument view borrows the caller's stack. Run the fallback before shrinking it.
        // Keeping the result in the receiver's slot preserves all older stack entries.
        stack[receiverIndex] = result ? *result
            : executeMethod(heap, allocationHeap, input, output, *target, sendReceiver, sendArguments);
        stack.resize(receiverIndex + 1);
    };

    while (pc < code.size()) {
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
            return constant(opcode & 0x03);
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
            return receiver;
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
        case Opcode::returnTop:
            if (stack.empty()) {
                throw std::runtime_error("ReturnTop requires a value on the stack");
            }
            return stack.back();
        default:
            throw std::runtime_error("Unknown opcode");
        }
    }

    throw std::runtime_error("Method ended without ReturnTop");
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
