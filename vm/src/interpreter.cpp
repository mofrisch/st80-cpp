#include "interpreter.hpp"
#include "primitives.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace st80 {
namespace {

enum class PushSource { field, temporary, literal };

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

    const auto pushIndexed = [&](PushSource source, std::size_t index) {
        switch (source) {
        case PushSource::field:
            if (receiver == Oop{}) {
                throw std::runtime_error("PushField requires a receiver");
            }
            stack.push_back(atIndex(heap.fields(receiver), index, "Field index out of range"));
            break;
        case PushSource::temporary:
            stack.push_back(atIndex(temporaries, index, "Temporary index out of range"));
            break;
        case PushSource::literal:
            stack.push_back(atIndex(literals, index, "Literal index out of range"));
            break;
        default:
            throw std::runtime_error("Unsupported extended push type");
        }
    };

    const auto storeAndPopTemporary = [&](std::size_t index) {
        if (index >= temporaries.size()) {
            throw std::runtime_error("Temporary index out of range");
        }
        if (stack.empty()) {
            throw std::runtime_error("StoreAndPopTemporary requires a value on the stack");
        }
        temporaries[index] = stack.back();
        stack.pop_back();
    };

    const auto jumpIfFalse = [&](std::size_t offset) {
        if (stack.empty()) {
            throw std::runtime_error("JumpIfFalse requires a condition on the stack");
        }
        if (offset >= code.size() - pc) {
            throw std::runtime_error("JumpIfFalse target out of range");
        }
        const auto condition = heap.asBoolean(stack.back());
        if (!condition.has_value()) {
            throw std::runtime_error("JumpIfFalse requires a Boolean condition");
        }
        stack.pop_back();
        if (!*condition) {
            pc += offset;
        }
    };

    const auto send = [&](std::size_t argumentCount, std::size_t selectorIndex) {
        if (argumentCount > 1) {
            throw std::runtime_error("Unsupported send argument count");
        }
        const auto selector = atIndex(literals, selectorIndex, "Literal index out of range");
        if (stack.size() <= argumentCount) {
            throw std::runtime_error(argumentCount == 0 ? "SendUnary requires a receiver on the stack"
                : "SendOne requires a receiver and an argument on the stack");
        }

        // At a send, the receiver is already on the stack immediately below its arguments.
        const auto receiverIndex = stack.size() - argumentCount - 1;
        const auto sendReceiver = stack[receiverIndex];
        const auto target = heap.lookupMethod(heap.classOf(sendReceiver), selector);
        if (!target) {
            throw std::runtime_error("Message not understood");
        }
        const auto sendArguments = std::span<const Oop>{stack}.last(argumentCount);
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
            pushIndexed(PushSource::field, opcode & 0x0F);
            continue;
        }
        if (inOpcodeRange(opcode, Opcode::pushTemporary, 16)) {
            pushIndexed(PushSource::temporary, opcode & 0x0F);
            continue;
        }
        if (inOpcodeRange(opcode, Opcode::pushLiteral, 32)) {
            pushIndexed(PushSource::literal, opcode & 0x1F);
            continue;
        }
        if (inOpcodeRange(opcode, Opcode::storeAndPopTemporary, 8)) {
            storeAndPopTemporary(opcode & 0x07);
            continue;
        }
        if (inOpcodeRange(opcode, Opcode::jumpIfFalse, 8)) {
            jumpIfFalse((opcode & 0x07) + 1);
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
                const auto distance = encodedOffset - offsetBias;
                if (distance >= code.size() - pc) {
                    throw std::runtime_error("LongJump target out of range");
                }
                pc += distance;
            }
            continue;
        }
        if (inOpcodeRange(opcode, Opcode::longJumpIfFalse, 4)) {
            const auto low = readByte("JumpIfFalse requires a jump offset");
            jumpIfFalse(((opcode & 0x03) << 8) | low);
            continue;
        }
        if (inOpcodeRange(opcode, Opcode::sendUnary, 32)) {
            send((opcode - std::to_underlying(Opcode::sendUnary)) >> 4, opcode & 0x0F);
            continue;
        }

        switch (static_cast<Opcode>(opcode)) {
        case Opcode::pushReceiver:
            if (receiver == Oop{}) {
                throw std::runtime_error("PushReceiver requires a receiver");
            }
            stack.push_back(receiver);
            break;
        case Opcode::extendedPush: {
            const auto descriptor = readByte("Extended push requires a descriptor");
            pushIndexed(static_cast<PushSource>(descriptor >> 6), descriptor & 0x3F);
            break;
        }
        case Opcode::extendedStoreAndPop: {
            const auto descriptor = readByte("Extended store and pop requires a descriptor");
            if ((descriptor >> 6) != std::to_underlying(PushSource::temporary)) {
                throw std::runtime_error("Unsupported extended store and pop type");
            }
            storeAndPopTemporary(descriptor & 0x3F);
            break;
        }
        case Opcode::extendedSend: {
            const auto descriptor = readByte("Send requires a descriptor");
            send(descriptor >> 5, descriptor & 0x1F);
            break;
        }
        case Opcode::doubleExtendedSend: {
            const auto argumentCount = readByte("Send requires an argument count");
            const auto selectorIndex = readByte("Send requires a selector index");
            send(argumentCount, selectorIndex);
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
