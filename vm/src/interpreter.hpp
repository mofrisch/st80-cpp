#pragma once

#include "heap.hpp"

namespace st80 {

enum class Opcode : unsigned char {
    pushLiteral = 0x01, // Followed by one byte containing the zero-based literal index.
    returnTop = 0x02   // Returns the object at the top of this invocation's stack.
};

// Throws std::runtime_error for malformed bytecode.
[[nodiscard]] Oop executeMethod(const Heap& heap, Oop method);

} // namespace st80
