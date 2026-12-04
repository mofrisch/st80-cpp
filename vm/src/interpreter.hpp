#pragma once

#include "heap.hpp"

#include <iosfwd>

namespace st80 {

struct TerminalInput;

// Blue Book bytecodes. Compact instruction families start at the values listed here.
enum class Opcode : unsigned char {
    pushField = 0x00,        // Low four bits select the receiver field.
    pushTemporary = 0x10,    // Low four bits select a slot in the temporary frame.
    pushLiteral = 0x20,      // Low five bits select the literal.
    storeAndPopTemporary = 0x68, // Low three bits select a slot in the temporary frame.
    pushReceiver = 0x70,
    returnTop = 0x7C,
    extendedPush = 0x80,
    extendedStoreAndPop = 0x82,
    extendedSend = 0x83,
    doubleExtendedSend = 0x84,
    popTop = 0x87,
    duplicateTop = 0x88,
    jumpIfFalse = 0x98,      // Low three bits encode the forward offset minus one.
    longJump = 0xA0,        // Opcode bits and the next byte encode a signed displacement.
    longJumpIfFalse = 0xAC,  // Low two bits and the following byte encode the offset.
    sendUnary = 0xD0,        // Low four bits select the selector literal.
    sendOne = 0xE0           // Low four bits select the selector literal.
};

// Runs the entry method's bytecodes without a receiver or arguments.
// Message sends can invoke primitives. Allocating primitives require a mutable heap.
// Throws std::runtime_error for malformed bytecode or a missing method.
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method);
[[nodiscard]] Oop executeMethod(const Heap& heap, Oop method);
// Supplies the input stream plus the bootstrapped SmallInteger class and nil from this heap.
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method, const TerminalInput& input);
// Supplies the output stream for sends to standardOutput, with optional terminal input.
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method, std::ostream& output);
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method, const TerminalInput& input, std::ostream& output);

} // namespace st80
