#include "interpreter.hpp"
#include "primitives.hpp"

#include <stdexcept>
#include <vector>

namespace st80 {
namespace {

Oop executeMethod(const Heap& heap, Heap* allocationHeap, const TerminalInput* input,
                  Oop method, Oop receiver,
                  std::span<const Oop> arguments) {
    const auto code = heap.bytecodes(method);
    const auto literals = heap.literals(method);

    // Each invocation has its own operand stack. The program counter points to the next byte.
    std::vector<Oop> stack;
    std::size_t pc = 0;

    const auto readOperand = [&](std::span<const Oop> values, const char* missingIndex,
                                 const char* invalidIndex) {
        if (pc == code.size()) {
            throw std::runtime_error(missingIndex);
        }
        const auto index = std::to_integer<std::size_t>(code[pc++]);
        if (index >= values.size()) {
            throw std::runtime_error(invalidIndex);
        }
        return values[index];
    };

    while (pc < code.size()) {
        const auto opcode = static_cast<Opcode>(code[pc++]);
        switch (opcode) {
        case Opcode::pushLiteral:
            stack.push_back(readOperand(literals, "PushLiteral requires a literal index",
                                        "Literal index out of range"));
            break;
        case Opcode::pushArgument:
            stack.push_back(readOperand(arguments, "PushArgument requires an argument index",
                                        "Argument index out of range"));
            break;
        case Opcode::pushReceiver:
            if (receiver == Oop{}) {
                throw std::runtime_error("PushReceiver requires a receiver");
            }
            stack.push_back(receiver);
            break;
        case Opcode::pushField:
            if (receiver == Oop{}) {
                throw std::runtime_error("PushField requires a receiver");
            }
            stack.push_back(readOperand(heap.fields(receiver), "PushField requires a field index",
                                        "Field index out of range"));
            break;
        case Opcode::jumpIfFalse: {
            if (pc == code.size()) {
                throw std::runtime_error("JumpIfFalse requires a jump offset");
            }
            if (stack.empty()) {
                throw std::runtime_error("JumpIfFalse requires a condition on the stack");
            }
            const auto offset = std::to_integer<std::size_t>(code[pc++]);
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
            break;
        }
        case Opcode::sendUnary:
        case Opcode::sendOne: {
            const bool unary = opcode == Opcode::sendUnary;
            const std::size_t argumentCount = unary ? 0 : 1;
            const auto selector = readOperand(literals,
                unary ? "SendUnary requires a selector index" : "SendOne requires a selector index",
                "Literal index out of range");
            if (stack.size() <= argumentCount) {
                throw std::runtime_error(unary ? "SendUnary requires a receiver on the stack"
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
                                             sendArguments, input);

            // The argument view borrows the caller's stack. Run the fallback before shrinking it.
            // Keeping the result in the receiver's slot preserves all older stack entries.
            stack[receiverIndex] = result ? *result
                : executeMethod(heap, allocationHeap, input, *target, sendReceiver, sendArguments);
            stack.resize(receiverIndex + 1);
            break;
        }
        case Opcode::popTop:
            if (stack.empty()) {
                throw std::runtime_error("PopTop requires a value on the stack");
            }
            stack.pop_back();
            break;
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
    return executeMethod(heap, &heap, nullptr, method, {}, {});
}

Oop executeMethod(const Heap& heap, Oop method) {
    return executeMethod(heap, nullptr, nullptr, method, {}, {});
}

Oop executeMethod(Heap& heap, Oop method, const TerminalInput& input) {
    return executeMethod(heap, &heap, &input, method, {}, {});
}

} // namespace st80
