#pragma once

#include "heap.hpp"

namespace st80 {

struct TerminalInput;

// Indexed instructions take one operand byte immediately after the opcode.
enum class Opcode : unsigned char {
    pushLiteral = 0x01, // Followed by one byte containing the zero-based literal index.
    returnTop = 0x02,  // Returns the object at the top of this invocation's stack.
    sendUnary = 0x03,  // Followed by a selector literal index. Replaces receiver with result.
    sendOne = 0x04,    // Followed by a selector literal index. Replaces receiver and argument with result.
    pushArgument = 0x05, // Followed by a zero-based argument index.
    pushReceiver = 0x06, // Pushes the receiver of this invocation (Smalltalk self).
    pushField = 0x07,    // Followed by a zero-based field index in the receiver.
    jumpIfFalse = 0x08,  // Pops a Boolean and skips the given number of bytes if false.
    popTop = 0x09        // Discards the object at the top of this invocation's stack.
};

// Runs the entry method's bytecodes without a receiver or arguments.
// Message sends can invoke primitives. Allocating primitives require a mutable heap.
// Throws std::runtime_error for malformed bytecode or a missing method.
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method);
[[nodiscard]] Oop executeMethod(const Heap& heap, Oop method);
// Supplies the input stream plus the bootstrapped SmallInteger class and nil from this heap.
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method, const TerminalInput& input);

} // namespace st80
