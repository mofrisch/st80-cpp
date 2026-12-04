#include "bootstrap_literals.hpp"
#include "bootstrap_compiler.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <system_error>
#include <utility>

namespace st80::bootstrap_source {
namespace {

constexpr std::string_view whitespace = " \t\r\n\f\v";
constexpr std::string_view digits = "0123456789";
constexpr std::string_view uppercase = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr std::string_view alphanumeric = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";

bool startsWithInteger(std::string_view text) {
    if (text.starts_with('-')) {
        text.remove_prefix(1);
    }
    return !text.empty() && digits.contains(text.front());
}

void rejectFractionalPart(std::string_view tail, int radix) {
    if (tail.size() < 2 || tail.front() != '.') {
        return;
    }
    const auto letterDigits = static_cast<std::size_t>(std::max(0, radix - 10));
    if (digits.find(tail[1]) < static_cast<std::size_t>(radix) ||
        uppercase.find(tail[1]) < letterDigits) {
        // A fraction dot belongs to the literal, even in a sequence of REPL statements.
        throw BootstrapSourceError("Unexpected text after expression");
    }
}

} // namespace

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

std::string_view trimLeading(std::string_view text) {
    while (true) {
        const auto first = text.find_first_not_of(whitespace);
        if (first == std::string_view::npos) {
            return {};
        }
        text.remove_prefix(first);
        if (text.front() != '"') {
            return text;
        }
        const auto end = text.find('"', 1);
        if (end == std::string_view::npos) {
            throw BootstrapSourceError("Expected the closing quote of a Smalltalk comment");
        }
        text.remove_prefix(end + 1);
    }
}

bool consumePrefix(std::string_view& source, std::string_view prefix) {
    source = trimLeading(source);
    if (!source.starts_with(prefix)) {
        return false;
    }
    source.remove_prefix(prefix.size());
    return true;
}

std::string_view readIdentifier(std::string_view& source) {
    source = trimLeading(source);
    if (source.empty() || digits.contains(source.front())) {
        return {};
    }
    const auto identifier = source.substr(0, source.find_first_not_of(alphanumeric));
    source.remove_prefix(identifier.size());
    return identifier;
}

std::string readQuotedText(std::string_view& source) {
    std::string literal;
    while (true) {
        const auto quote = source.find('\'');
        if (quote == std::string_view::npos) {
            throw BootstrapSourceError("Unterminated String literal");
        }
        literal.append(source.substr(0, quote));
        source.remove_prefix(quote + 1);
        if (!source.starts_with('\'')) {
            return literal;
        }
        // A doubled quote denotes a single quote inside a Smalltalk literal.
        literal += '\'';
        source.remove_prefix(1);
    }
}

std::string_view readKeywordPart(std::string_view& source) {
    auto tail = source;
    const auto name = readIdentifier(tail);
    if (name.empty() || !tail.starts_with(':') || tail.starts_with(":=")) {
        return {};
    }
    tail.remove_prefix(1);
    source = tail;
    return {name.data(), name.size() + 1};
}

std::string_view readBinarySpelling(std::string_view& source) {
    constexpr std::string_view characters = "+-*/\\~<>=@%&|?,";
    source = trimLeading(source);
    const auto count = std::min<std::size_t>({source.size(), 2, source.find_first_not_of(characters)});
    const auto name = source.substr(0, count);
    source.remove_prefix(count);
    return name;
}

namespace {

std::string readUnquotedSymbolText(std::string_view& source) {
    if (auto part = readKeywordPart(source); !part.empty()) {
        std::string selector{part};
        while (trimLeading(source).size() == source.size()) {
            part = readKeywordPart(source);
            if (part.empty()) {
                break;
            }
            selector.append(part);
        }
        return selector;
    }
    auto symbol = readIdentifier(source);
    if (symbol.empty()) {
        symbol = readBinarySpelling(source);
    }
    return std::string{symbol};
}

} // namespace

std::string readSymbolText(std::string_view& source) {
    if (consumePrefix(source, "'")) {
        return readQuotedText(source);
    }
    auto symbol = readUnquotedSymbolText(source);
    if (symbol.empty()) {
        throw BootstrapSourceError("Expected a Symbol after #");
    }
    return symbol;
}

namespace {

std::int64_t parseSmallInteger(std::string_view literal) {
    constexpr auto invalid = "Expected a decimal SmallInteger literal";
    if (literal.empty()) {
        throw BootstrapSourceError(invalid);
    }

    const auto* literalEnd = literal.data() + literal.size();
    std::int64_t value{};
    const auto [end, error] = std::from_chars(literal.data(), literalEnd, value);
    if (error == std::errc::result_out_of_range) {
        throw BootstrapSourceError("SmallInteger literal out of range");
    }
    if (error != std::errc{} || end != literalEnd) {
        throw BootstrapSourceError(invalid);
    }
    return value;
}

} // namespace

std::int64_t readIntegerLiteral(std::string_view& source) {
    source = trimLeading(source);
    const auto leadingSign = source.starts_with('-');
    const auto end = source.find_first_not_of(digits, leadingSign ? 1 : 0);
    const auto prefix = source.substr(0, end);
    const auto radixLength = prefix.size() - static_cast<std::size_t>(leadingSign);
    auto tail = source.substr(prefix.size());
    if (radixLength == 0 || !tail.starts_with('r')) {
        const auto value = parseSmallInteger(prefix);
        rejectFractionalPart(tail, 10);
        source = tail;
        return value;
    }

    int radix{};
    const auto* radixEnd = prefix.data() + prefix.size();
    const auto result = std::from_chars(prefix.data() + leadingSign, radixEnd, radix);
    if (result.ec != std::errc{} || radix < 2 || radix > 36) {
        throw BootstrapSourceError("Radix must be between 2 and 36");
    }

    tail.remove_prefix(1);
    const auto radixSign = tail.starts_with('-');
    if (radixSign) {
        tail.remove_prefix(1);
    }
    const auto spelling = tail.substr(0, tail.find_first_not_of(alphanumeric));
    if (spelling.empty() || (leadingSign && radixSign) ||
        std::ranges::any_of(spelling, [](char digit) { return !digits.contains(digit) && !uppercase.contains(digit); })) {
        throw BootstrapSourceError("Invalid digits in radix SmallInteger literal");
    }

    std::uint64_t magnitude{};
    const auto* spellingEnd = spelling.data() + spelling.size();
    const auto [parsed, error] = std::from_chars(spelling.data(), spellingEnd, magnitude, radix);
    if (error == std::errc::invalid_argument || (error == std::errc{} && parsed != spellingEnd)) {
        throw BootstrapSourceError("Invalid digits in radix SmallInteger literal");
    }
    const auto negative = leadingSign || radixSign;
    constexpr auto maxPositive = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    constexpr auto maxNegative = maxPositive + 1;
    if (error == std::errc::result_out_of_range || magnitude > (negative ? maxNegative : maxPositive)) {
        throw BootstrapSourceError("SmallInteger literal out of range");
    }

    tail.remove_prefix(spelling.size());
    rejectFractionalPart(tail, radix);
    source = tail;
    if (negative && magnitude == maxNegative) {
        return std::numeric_limits<std::int64_t>::min();
    }
    const auto value = static_cast<std::int64_t>(magnitude);
    return negative ? -value : value;
}

Oop readCharacterLiteral(const Heap& heap, std::string_view& source) {
    if (source.empty()) {
        throw BootstrapSourceError("Expected a character after $");
    }
    const auto character = heap.characterObject(static_cast<unsigned char>(source.front()));
    if (!character) {
        throw BootstrapSourceError("Character literals require a bootstrapped character table");
    }
    source.remove_prefix(1);
    return *character;
}

namespace {

LiteralArray scanArray(const Heap& heap, std::string_view& source, unsigned depth) {
    if (depth >= 128) {
        throw BootstrapSourceError("Array literal is nested too deeply");
    }
    LiteralArray elements;
    while (!consumePrefix(source, ")")) {
        if (source.empty()) {
            throw BootstrapSourceError("Expected a closing parenthesis in Array literal");
        }
        if (consumePrefix(source, "(") || consumePrefix(source, "#(")) {
            elements.push_back({scanArray(heap, source, depth + 1)});
        } else if (consumePrefix(source, "'")) {
            elements.push_back({readQuotedText(source)});
        } else if (consumePrefix(source, "$")) {
            elements.push_back({readCharacterLiteral(heap, source)});
        } else if (consumePrefix(source, "#")) {
            elements.push_back({LiteralSymbol{readSymbolText(source)}});
        } else if (startsWithInteger(source)) {
            elements.push_back({readIntegerLiteral(source)});
        } else {
            // Inside an Array literal, bare words denote Symbols, including nil, true and false.
            auto symbol = readUnquotedSymbolText(source);
            if (symbol.empty()) {
                throw BootstrapSourceError("Expected an element in Array literal");
            }
            elements.push_back({LiteralSymbol{std::move(symbol)}});
        }
    }
    return elements;
}

Oop materializeArray(Heap& heap, const BootstrapObjects& objects, const LiteralArray& literal) {
    const auto klass = heap.findClass("Array");
    if (!klass) {
        throw BootstrapSourceError("Array literals require a bootstrapped Array class");
    }
    const auto array = heap.instantiate(*klass, literal.size());
    if (!array) {
        throw BootstrapSourceError("Array literal exceeds the supported indexed size");
    }
    const auto fields = heap.fields(*array).last(literal.size());
    std::ranges::transform(literal, fields.begin(), [&](const LiteralValue& element) {
        return materializeLiteral(heap, objects, element);
    });
    return *array;
}

} // namespace

LiteralArray readArrayLiteral(const Heap& heap, std::string_view& source) {
    return scanArray(heap, source, 0);
}

Oop materializeLiteral(Heap& heap, const BootstrapObjects& objects, const LiteralValue& literal) {
    if (const auto* integer = std::get_if<std::int64_t>(&literal.value)) {
        return heap.newSmallInteger(objects.smallIntegerClass, *integer);
    }
    if (const auto* string = std::get_if<std::string>(&literal.value)) {
        return heap.newString(objects.stringClass, *string);
    }
    if (const auto* symbol = std::get_if<LiteralSymbol>(&literal.value)) {
        return heap.internSymbol(symbol->spelling);
    }
    if (const auto* elements = std::get_if<LiteralArray>(&literal.value)) {
        return materializeArray(heap, objects, *elements);
    }
    return std::get<Oop>(literal.value);
}

} // namespace st80::bootstrap_source
