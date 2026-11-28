#include "interpreter.hpp"

#include <stdexcept>
#include <vector>

namespace st80 {
namespace {

Oop executeMethod(const Heap& heap, Oop method, std::span<const Oop> arguments) {
    const auto code = heap.bytecodes(method);
    const auto literals = heap.literals(method);
    std::vector<Oop> stack;
    std::size_t pc = 0;

    const auto readLiteral = [&](const char* missingIndex) {
        if (pc == code.size()) {
            throw std::runtime_error(missingIndex);
        }
        const auto index = std::to_integer<std::size_t>(code[pc++]);
        if (index >= literals.size()) {
            throw std::runtime_error("Literal index out of range");
        }
        return literals[index];
    };

    while (pc < code.size()) {
        const auto opcode = static_cast<Opcode>(code[pc++]);
        switch (opcode) {
        case Opcode::pushLiteral:
            stack.push_back(readLiteral("PushLiteral requires a literal index"));
            break;
        case Opcode::pushArgument: {
            if (pc == code.size()) {
                throw std::runtime_error("PushArgument requires an argument index");
            }
            const auto index = std::to_integer<std::size_t>(code[pc++]);
            if (index >= arguments.size()) {
                throw std::runtime_error("Argument index out of range");
            }
            stack.push_back(arguments[index]);
            break;
        }
        case Opcode::sendUnary:
        case Opcode::sendOne: {
            const bool unary = opcode == Opcode::sendUnary;
            const std::size_t argumentCount = unary ? 0 : 1;
            const auto selector = readLiteral(unary ? "SendUnary requires a selector index"
                                                    : "SendOne requires a selector index");
            if (stack.size() <= argumentCount) {
                throw std::runtime_error(unary ? "SendUnary requires a receiver on the stack"
                                               : "SendOne requires a receiver and an argument on the stack");
            }
            const auto receiverIndex = stack.size() - argumentCount - 1;
            const auto target = heap.lookupMethod(heap.classOf(stack[receiverIndex]), selector);
            if (!target) {
                throw std::runtime_error("Message not understood");
            }
            const auto result = executeMethod(heap, *target, std::span{stack}.last(argumentCount));
            stack.resize(receiverIndex + 1);
            stack.back() = result;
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

Oop executeMethod(const Heap& heap, Oop method) {
    return executeMethod(heap, method, {});
}

} // namespace st80
