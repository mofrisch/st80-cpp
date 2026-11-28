#include "interpreter.hpp"

#include <array>
#include <stdexcept>
#include <string_view>

using st80::Opcode;

int main() {
    st80::Heap heap;
    const auto first = heap.newInstance({}, 0);
    const auto second = heap.newInstance({}, 0);
    const std::array literals{first, second};
    const auto push = static_cast<std::byte>(Opcode::pushLiteral);
    const auto ret = static_cast<std::byte>(Opcode::returnTop);

    const std::array code{push, std::byte{0}, push, std::byte{1}, ret};
    const auto method = heap.newCompiledMethod({}, literals, code);
    if (st80::executeMethod(heap, method) != second) {
        throw std::runtime_error("Expected the last pushed literal");
    }

    const auto expectFailure = [&](std::span<const std::byte> malformed, std::string_view message) {
        const auto invalidMethod = heap.newCompiledMethod({}, literals, malformed);
        try {
            static_cast<void>(st80::executeMethod(heap, invalidMethod));
        } catch (const std::runtime_error& error) {
            if (error.what() == message) {
                return;
            }
            throw;
        }
        throw std::runtime_error("Malformed bytecode was accepted");
    };

    expectFailure(std::array{push}, "PushLiteral requires a literal index");
    expectFailure(std::array{push, std::byte{2}, ret}, "Literal index out of range");
    expectFailure(std::array{ret}, "ReturnTop requires a value on the stack");
    expectFailure(std::array{std::byte{0xff}}, "Unknown opcode");
    expectFailure(std::array{push, std::byte{0}}, "Method ended without ReturnTop");
}
