#include "interpreter.hpp"

#include <stdexcept>
#include <vector>

namespace st80 {

Oop executeMethod(const Heap& heap, Oop method) {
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
        switch (static_cast<Opcode>(code[pc++])) {
        case Opcode::pushLiteral:
            stack.push_back(readLiteral("PushLiteral requires a literal index"));
            break;
        case Opcode::sendUnary: {
            const auto selector = readLiteral("SendUnary requires a selector index");
            if (stack.empty()) {
                throw std::runtime_error("SendUnary requires a receiver on the stack");
            }
            const auto target = heap.lookupMethod(heap.classOf(stack.back()), selector);
            if (!target) {
                throw std::runtime_error("Message not understood");
            }
            stack.back() = executeMethod(heap, *target);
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

} // namespace st80
