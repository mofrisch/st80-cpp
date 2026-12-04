#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <system_error>

namespace st80 {
namespace {

constexpr std::string_view whitespace = " \t\r\n\f\v";

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

std::int64_t parseSmallInteger(std::string_view literal) {
    if (literal.empty()) {
        throw std::runtime_error("Expected a decimal SmallInteger literal");
    }

    const auto* literalEnd = literal.data() + literal.size();
    std::int64_t value{};
    const auto [end, error] = std::from_chars(literal.data(), literalEnd, value);
    if (error == std::errc::result_out_of_range) {
        throw std::runtime_error("SmallInteger literal out of range");
    }
    if (error != std::errc{} || end != literalEnd) {
        throw std::runtime_error("Expected a decimal SmallInteger literal");
    }
    return value;
}

} // namespace

Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                               std::string_view source) {
    source = trim(source);
    const auto separator = std::min(source.find_first_of(whitespace), source.find('+'));
    const auto value = parseSmallInteger(source.substr(0, separator));
    const auto message = separator == std::string_view::npos
        ? std::string_view{} : trim(source.substr(separator));

    constexpr auto pushLiteral = static_cast<std::byte>(Opcode::pushLiteral);
    constexpr auto returnTop = static_cast<std::byte>(Opcode::returnTop);
    if (message.starts_with('+')) {
        const auto argument = parseSmallInteger(trim(message.substr(1)));
        const auto receiver = heap.newSmallInteger(objects.smallIntegerClass, value);
        const auto operand = heap.newSmallInteger(objects.smallIntegerClass, argument);
        constexpr auto sendOne = static_cast<std::byte>(Opcode::sendOne);
        constexpr std::array bytecodes{pushLiteral, std::byte{0}, pushLiteral, std::byte{1},
                                       sendOne, std::byte{2}, returnTop};
        return heap.newCompiledMethod({}, std::array{receiver, operand, objects.additionSelector},
                                      bytecodes);
    }

    if (!message.empty() && message != "yourself") {
        throw std::runtime_error("Expected yourself or + after the SmallInteger literal");
    }
    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, value);
    if (message.empty()) {
        constexpr std::array bytecodes{pushLiteral, std::byte{0}, returnTop};
        return heap.newCompiledMethod({}, std::array{integer}, bytecodes);
    }

    constexpr auto sendUnary = static_cast<std::byte>(Opcode::sendUnary);
    constexpr std::array bytecodes{pushLiteral, std::byte{0}, sendUnary, std::byte{1}, returnTop};
    return heap.newCompiledMethod({}, std::array{integer, objects.yourselfSelector}, bytecodes);
}

} // namespace st80
