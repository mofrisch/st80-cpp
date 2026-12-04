#pragma once

#include "heap.hpp"

#include <iosfwd>
#include <optional>
#include <span>

namespace st80 {

enum class Primitive : unsigned int {
    none = 0,
    smallIntegerAdd = 1,
    smallIntegerSubtract = 2,
    smallIntegerLessThan = 3,
    smallIntegerGreaterThan = 4,
    smallIntegerEqual = 7,
    smallIntegerMultiply = 9,
    smallIntegerModulo = 11,
    smallIntegerFloorDivide = 12,
    smallIntegerQuotient = 13,
    size = 62,
    stringAt = 63,
    objectInstVarAt = 73,
    objectIdentity = 110,
    objectClass = 111,
    nextByte = 128, // First implementation-private index in the Blue Book.
    stringByteAt = 129,
    byteWriteBufferNextPutByte = 130,
    byteWriteBufferContents = 131,
    terminalOutputNextPutByte = 132,
    byteWriteBufferNew = 133,
    bootstrapEvaluate = 134,
    className = 135,
    classSuperclass = 136
};

struct TerminalInput {
    std::istream& stream;
    Oop smallIntegerClass;
    Oop nilObject;
};

// An empty optional requests bytecode fallback. An engaged optional can hold an empty Oop.
[[nodiscard]] std::optional<Oop> tryPrimitive(const Heap& heap, Heap* allocationHeap,
                                             Primitive primitive, Oop receiver,
                                             std::span<const Oop> arguments,
                                             const TerminalInput* input = nullptr,
                                             std::ostream* output = nullptr,
                                             Oop method = {});

} // namespace st80
