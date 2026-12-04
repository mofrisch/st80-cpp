#pragma once

#include "interpreter.hpp"

#include <array>
#include <stdexcept>

namespace st80::test {

inline constexpr auto pushLiteral = static_cast<std::byte>(Opcode::pushLiteral);
inline constexpr auto sendUnary = static_cast<std::byte>(Opcode::sendUnary);
inline constexpr auto sendOne = static_cast<std::byte>(Opcode::sendOne);
inline constexpr auto returnTop = static_cast<std::byte>(Opcode::returnTop);

inline constexpr std::array returnLiteral{pushLiteral, std::byte{0}, returnTop};
inline constexpr std::array sendUnaryAndReturn{
    pushLiteral, std::byte{0}, sendUnary, std::byte{1}, returnTop,
};
inline constexpr std::array sendOneAndReturn{
    pushLiteral, std::byte{0}, pushLiteral, std::byte{1}, sendOne, std::byte{2}, returnTop,
};

inline void expectResult(const Heap& heap, Oop method, Oop expected, const char* message) {
    if (executeMethod(heap, method) != expected) {
        throw std::runtime_error(message);
    }
}

} // namespace st80::test
