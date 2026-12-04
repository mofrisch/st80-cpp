#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace st80 {
namespace {

constexpr std::string_view whitespace = " \t\r\n\f\v";
constexpr auto pushArgument = static_cast<std::byte>(Opcode::pushArgument);
constexpr auto pushLiteral = static_cast<std::byte>(Opcode::pushLiteral);
constexpr auto returnTop = static_cast<std::byte>(Opcode::returnTop);
constexpr auto sendOne = static_cast<std::byte>(Opcode::sendOne);
constexpr auto sendUnary = static_cast<std::byte>(Opcode::sendUnary);

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

bool consumePrefix(std::string_view& source, std::string_view prefix) {
    source = trim(source);
    if (!source.starts_with(prefix)) {
        return false;
    }
    source.remove_prefix(prefix.size());
    return true;
}

std::string_view readIdentifier(std::string_view& source) {
    constexpr std::string_view characters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    constexpr std::string_view digits = "0123456789";
    source = trim(source);
    if (source.empty() || digits.contains(source.front())) {
        return {};
    }
    const auto identifier = source.substr(0, source.find_first_not_of(characters));
    source.remove_prefix(identifier.size());
    return identifier;
}

std::string_view readMethodArgument(std::string_view& source) {
    constexpr std::array<std::string_view, 5> reserved{"self", "super", "true", "false", "nil"};
    const auto argument = readIdentifier(source);
    return std::ranges::find(reserved, argument) == reserved.end() ? argument : std::string_view{};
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

Oop compileIfTrue(Heap& heap, const BootstrapObjects& objects, Oop condition,
                  std::string_view message) {
    constexpr std::string_view selector = "ifTrue:";
    if (!message.starts_with(selector)) {
        throw std::runtime_error("Expected ifTrue: after the Boolean literal");
    }

    const auto block = trim(message.substr(selector.size()));
    if (!block.starts_with('[') || !block.ends_with(']')) {
        throw std::runtime_error("Expected a bracketed block after ifTrue:");
    }
    const auto value = parseSmallInteger(trim(block.substr(1, block.size() - 2)));
    const auto result = heap.newSmallInteger(objects.smallIntegerClass, value);

    constexpr auto jumpIfFalse = static_cast<std::byte>(Opcode::jumpIfFalse);
    // Skip the two bytes of pushLiteral and the single byte of returnTop.
    constexpr std::byte skipTrueBranch{3};
    constexpr std::array bytecodes{
        pushLiteral, std::byte{0}, jumpIfFalse, skipTrueBranch,
        pushLiteral, std::byte{1}, returnTop,
        pushLiteral, std::byte{2}, returnTop,
    };
    return heap.newCompiledMethod({}, std::array{condition, result, objects.nilObject}, bytecodes);
}

BootstrapMethod installBootstrapMethod(Heap& heap, Oop method) {
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto selector = heap.newInstance({}, 0);
    heap.installMethod(klass, selector, method);
    return {receiver, selector};
}

} // namespace

BootstrapScanner loadBootstrapScanner(Heap& heap, const BootstrapObjects& objects,
                                     std::string_view source) {
    constexpr auto invalidMethod = "Expected firstByteOf: with an argument and a byteAt: return";
    if (!consumePrefix(source, "firstByteOf:")) {
        throw std::runtime_error(invalidMethod);
    }

    const auto argument = readMethodArgument(source);
    if (argument.empty() || !consumePrefix(source, "^") ||
        readIdentifier(source) != argument || !consumePrefix(source, "byteAt:")) {
        throw std::runtime_error(invalidMethod);
    }

    const auto index = parseSmallInteger(trim(source));
    const auto indexLiteral = heap.newSmallInteger(objects.smallIntegerClass, index);
    constexpr std::array bytecodes{
        pushArgument, std::byte{0}, pushLiteral, std::byte{0}, sendOne, std::byte{1}, returnTop,
    };
    const auto method = heap.newCompiledMethod({}, std::array{indexLiteral, objects.byteAtSelector},
                                               bytecodes);

    const auto scanner = installBootstrapMethod(heap, method);
    return {scanner.receiver, scanner.selector};
}

BootstrapMethod loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                    std::string_view source) {
    constexpr auto invalidMethod = "Expected a one-argument method ending with a nextByte return";
    if (readIdentifier(source).empty() || !source.starts_with(':')) {
        throw std::runtime_error(invalidMethod);
    }
    source.remove_prefix(1);
    const auto argument = readMethodArgument(source);
    if (argument.empty()) {
        throw std::runtime_error(invalidMethod);
    }

    constexpr auto popTop = static_cast<std::byte>(Opcode::popTop);
    std::vector<std::byte> bytecodes;
    while (true) {
        const auto returns = consumePrefix(source, "^");
        if (readIdentifier(source) != argument || readIdentifier(source) != "nextByte") {
            throw std::runtime_error(invalidMethod);
        }
        bytecodes.insert(bytecodes.end(), {pushArgument, std::byte{0}, sendUnary, std::byte{0}});

        const auto hasPeriod = consumePrefix(source, ".");
        if (returns) {
            if (!trim(source).empty()) {
                throw std::runtime_error(invalidMethod);
            }
            bytecodes.push_back(returnTop);
            const auto method = heap.newCompiledMethod({}, std::array{objects.nextByteSelector}, bytecodes);
            return installBootstrapMethod(heap, method);
        }
        if (!hasPeriod) {
            throw std::runtime_error(invalidMethod);
        }
        bytecodes.push_back(popTop);
    }
}

Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                               std::string_view source) {
    source = trim(source);
    const auto separator = std::min(source.find_first_of(whitespace), source.find('+'));
    const auto receiverLiteral = source.substr(0, separator);
    const auto message = separator == std::string_view::npos
        ? std::string_view{} : trim(source.substr(separator));

    if (receiverLiteral == "true" || receiverLiteral == "false") {
        const auto condition = receiverLiteral == "true" ? objects.trueObject : objects.falseObject;
        return compileIfTrue(heap, objects, condition, message);
    }

    const auto value = parseSmallInteger(receiverLiteral);
    if (message.starts_with('+')) {
        const auto argument = parseSmallInteger(trim(message.substr(1)));
        const auto receiver = heap.newSmallInteger(objects.smallIntegerClass, value);
        const auto operand = heap.newSmallInteger(objects.smallIntegerClass, argument);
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

    constexpr std::array bytecodes{pushLiteral, std::byte{0}, sendUnary, std::byte{1}, returnTop};
    return heap.newCompiledMethod({}, std::array{integer, objects.yourselfSelector}, bytecodes);
}

} // namespace st80
