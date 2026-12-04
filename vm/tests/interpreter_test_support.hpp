#pragma once

#include "interpreter.hpp"

#include <array>
#include <cstddef>
#include <stdexcept>

namespace st80::test {

inline constexpr auto pushLiteral = std::byte{0x20};
inline constexpr auto sendUnary = std::byte{0xD0};
inline constexpr auto sendOne = std::byte{0xE0};
inline constexpr auto returnTop = std::byte{0x7C};

constexpr std::byte literalAt(std::size_t index) {
    return static_cast<std::byte>(std::to_integer<std::size_t>(pushLiteral) + index);
}

constexpr std::byte sendUnaryAt(std::size_t index) {
    return static_cast<std::byte>(std::to_integer<std::size_t>(sendUnary) + index);
}

constexpr std::byte sendOneAt(std::size_t index) {
    return static_cast<std::byte>(std::to_integer<std::size_t>(sendOne) + index);
}

inline constexpr std::array returnLiteral{literalAt(0), returnTop};
inline constexpr std::array sendUnaryAndReturn{
    literalAt(0), sendUnaryAt(1), returnTop,
};
inline constexpr std::array sendOneAndReturn{
    literalAt(0), literalAt(1), sendOneAt(2), returnTop,
};

inline void expectResult(const Heap& heap, Oop method, Oop expected, const char* message) {
    if (executeMethod(heap, method) != expected) {
        throw std::runtime_error(message);
    }
}

} // namespace st80::test
