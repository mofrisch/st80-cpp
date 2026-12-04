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
    pushLiteralVariable = 0x40, // Low five bits select an Association literal.
    storeAndPopField = 0x60, // Low three bits select the receiver field.
    storeAndPopTemporary = 0x68, // Low three bits select a slot in the temporary frame.
    pushReceiver = 0x70,
    pushTrue = 0x71,
    pushFalse = 0x72,
    pushNil = 0x73,
    pushMinusOne = 0x74,
    pushZero = 0x75,
    pushOne = 0x76,
    pushTwo = 0x77,
    returnReceiver = 0x78,
    returnTrue = 0x79,
    returnFalse = 0x7A,
    returnNil = 0x7B,
    returnTop = 0x7C,
    returnBlockTop = 0x7D,
    extendedPush = 0x80,
    extendedStore = 0x81,
    extendedStoreAndPop = 0x82,
    extendedSend = 0x83,
    doubleExtendedSend = 0x84,
    extendedSuperSend = 0x85,
    doubleExtendedSuperSend = 0x86,
    popTop = 0x87,
    duplicateTop = 0x88,
    pushActiveContext = 0x89,
    shortJump = 0x90,        // Low three bits encode the forward offset minus one.
    jumpIfFalse = 0x98,      // Low three bits encode the forward offset minus one.
    longJump = 0xA0,        // Opcode bits and the next byte encode a signed displacement.
    longJumpIfTrue = 0xA8,
    longJumpIfFalse = 0xAC,  // Low two bits and the following byte encode the offset.
    sendArithmetic = 0xB0, // Index into the first half of the special-selector table.
    sendSpecial = 0xC0,
    sendUnary = 0xD0,        // Low four bits select the selector literal.
    sendOne = 0xE0,
    sendTwo = 0xF0
};

// Runs the entry method's bytecodes without a receiver or arguments.
// Message sends can invoke primitives. Allocating primitives require a mutable heap.
// When automatic collection is enabled, keep any extra native handles in a Heap::RootScope.
// Throws std::runtime_error for malformed bytecode or a missing method.
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method);
[[nodiscard]] Oop executeMethod(const Heap& heap, Oop method);
// Supplies the input stream plus the bootstrapped SmallInteger class and nil from this heap.
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method, const TerminalInput& input);
// Supplies the output stream for sends to standardOutput, with optional terminal input.
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method, std::ostream& output);
[[nodiscard]] Oop executeMethod(Heap& heap, Oop method, const TerminalInput& input, std::ostream& output);

} // namespace st80
