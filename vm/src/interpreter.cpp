#include "interpreter.hpp"

#include <stdexcept>
#include <vector>

namespace st80 {

Oop executeMethod(const Heap& heap, Oop method) {
    const auto code = heap.bytecodes(method);
    const auto literals = heap.literals(method);
    std::vector<Oop> stack;
    std::size_t pc = 0;

    while (pc < code.size()) {
        switch (static_cast<Opcode>(code[pc++])) {
        case Opcode::pushLiteral: {
            if (pc == code.size()) {
                throw std::runtime_error("PushLiteral requires a literal index");
            }
            const auto index = std::to_integer<std::size_t>(code[pc++]);
            if (index >= literals.size()) {
                throw std::runtime_error("Literal index out of range");
            }
            stack.push_back(literals[index]);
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
