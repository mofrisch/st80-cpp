#pragma once

#include "bootstrap.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace st80::bootstrap_source {

std::string_view trim(std::string_view text);
std::string_view trimLeading(std::string_view text);
bool consumePrefix(std::string_view& source, std::string_view prefix);
std::string_view readIdentifier(std::string_view& source);
std::string readQuotedText(std::string_view& source);
std::string_view readKeywordPart(std::string_view& source);
std::string_view readBinarySpelling(std::string_view& source);
std::string readSymbolText(std::string_view& source);

std::int64_t readIntegerLiteral(std::string_view& source);
Oop readCharacterLiteral(const Heap& heap, std::string_view& source);

struct LiteralSymbol {
    std::string spelling;
    bool operator==(const LiteralSymbol&) const = default;
};

struct LiteralValue {
    using Array = std::vector<LiteralValue>;
    std::variant<Oop, std::int64_t, std::string, LiteralSymbol, Array> value;
    bool operator==(const LiteralValue&) const = default;
};

using LiteralArray = LiteralValue::Array;

// The opening tokens have already been consumed. Parsing performs no heap allocations.
LiteralArray readArrayLiteral(const Heap& heap, std::string_view& source);
Oop materializeLiteral(Heap& heap, const BootstrapObjects& objects, const LiteralValue& literal);

} // namespace st80::bootstrap_source
