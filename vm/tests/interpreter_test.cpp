#include "bootstrap.hpp"
#include "interpreter.hpp"
#include "interpreter_test_support.hpp"
#include "primitives.hpp"
#include "test_runner.hpp"

#include <array>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using st80::Heap;
using st80::Oop;
using st80::Opcode;
using st80::test::expectResult;
using st80::test::literalAt;
using st80::test::returnLiteral;
using st80::test::returnTop;
using st80::test::sendOneAndReturn;
using st80::test::sendOneAt;
using st80::test::sendUnaryAndReturn;
using st80::test::sendUnaryAt;

constexpr auto pushTemporary = static_cast<std::byte>(Opcode::pushTemporary);
constexpr auto pushReceiver = static_cast<std::byte>(Opcode::pushReceiver);
constexpr auto pushField = static_cast<std::byte>(Opcode::pushField);
constexpr auto extendedPush = static_cast<std::byte>(Opcode::extendedPush);
constexpr auto extendedSend = static_cast<std::byte>(Opcode::extendedSend);
constexpr auto doubleExtendedSend = static_cast<std::byte>(Opcode::doubleExtendedSend);
constexpr auto longJumpIfFalse = static_cast<std::byte>(Opcode::longJumpIfFalse);
constexpr auto popTop = static_cast<std::byte>(Opcode::popTop);

constexpr std::array returnArgument{pushTemporary, returnTop};
constexpr std::array returnReceiver{pushReceiver, returnTop};
constexpr std::array returnFirstField{pushField, returnTop};

// Match the exact error so a fixture cannot pass by failing at an earlier instruction.
void expectFailure(Heap& heap, std::span<const std::byte> bytecodes, std::string_view message,
                   std::span<const Oop> literals = {}, std::size_t temporaryCount = 0) {
    const auto method = heap.newCompiledMethod({}, literals, bytecodes, 0, temporaryCount);
    try {
        static_cast<void>(st80::executeMethod(heap, method));
    } catch (const std::runtime_error& error) {
        if (error.what() == message) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected interpreter failure: " + std::string(message));
}

void returnsSmallIntegerFromBlueBookLiteralBytecode() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto literal = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const std::array code{std::byte{0x20}, std::byte{0x7C}};
    const auto method = heap.newCompiledMethod({}, std::array{literal}, code);

    const auto result = st80::executeMethod(heap, method);
    if (result != literal || heap.classOf(result) != objects.smallIntegerClass ||
        heap.smallIntegerValue(result) != 42) {
        throw std::runtime_error("Expected Blue Book bytecode 20 7C to return literal 0 as SmallInteger 42");
    }
}

void returnsTopLiteral() {
    Heap heap;
    const auto first = heap.newInstance({}, 0);
    const auto second = heap.newInstance({}, 0);
    const std::array code{literalAt(0), literalAt(1), returnTop};
    const auto method = heap.newCompiledMethod({}, std::array{first, second}, code);

    expectResult(heap, method, second, "Expected the last pushed literal");
}

void discardsOnlyTopValue() {
    Heap heap;
    const auto first = heap.newInstance({}, 0);
    const auto second = heap.newInstance({}, 0);
    const std::array code{literalAt(0), literalAt(1), popTop, returnTop};
    const auto method = heap.newCompiledMethod({}, std::array{first, second}, code);

    expectResult(heap, method, first, "PopTop must leave the preceding value on the stack");
}

void duplicatesTopLiteralByIdentity() {
    Heap heap;
    const auto literal = heap.newInstance({}, 0);
    const std::array literals{literal};
    constexpr std::array returnOriginal{
        std::byte{0x20}, std::byte{0x88}, std::byte{0x87}, std::byte{0x7C},
    };
    constexpr std::array returnCopy{std::byte{0x20}, std::byte{0x88}, std::byte{0x7C}};

    const auto originalMethod = heap.newCompiledMethod({}, literals, returnOriginal);
    const auto copyMethod = heap.newCompiledMethod({}, literals, returnCopy);
    expectResult(heap, originalMethod, literal, "Popping the duplicate must leave the original literal");
    expectResult(heap, copyMethod, literal, "The duplicate must be the same Oop as the literal");
}

void jumpsOnlyForFalse() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto trueResult = heap.newInstance({}, 0);
    const auto falseResult = heap.newInstance({}, 0);

    // The low three bits encode one less than the two bytes of the fall-through path.
    const std::array code{
        literalAt(0), std::byte{0x99}, literalAt(1), returnTop, literalAt(2), returnTop,
    };
    const auto trueMethod = heap.newCompiledMethod(
        {}, std::array{objects.trueObject, trueResult, falseResult}, code);
    const auto falseMethod = heap.newCompiledMethod(
        {}, std::array{objects.falseObject, trueResult, falseResult}, code);

    expectResult(heap, trueMethod, trueResult, "A true condition must continue at the next instruction");
    expectResult(heap, falseMethod, falseResult, "A false condition must jump forward by the offset");
}

void jumpsWithLongConditionalOffset() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto fallThrough = heap.newInstance({}, 0);
    const auto target = heap.newInstance({}, 0);
    constexpr auto offset = 0x101;
    constexpr auto nextInstruction = 3;
    std::array<std::byte, nextInstruction + offset + 2> code{};
    code[0] = literalAt(0);
    code[1] = std::byte{0xAD};
    code[2] = std::byte{0x01};
    code[nextInstruction] = literalAt(1);
    code[nextInstruction + 1] = returnTop;
    code[nextInstruction + offset] = literalAt(2);
    code[nextInstruction + offset + 1] = returnTop;
    const auto method = heap.newCompiledMethod({}, std::array{objects.falseObject, fallThrough, target}, code);

    expectResult(heap, method, target, "The long jump must use both high and low offset bits");
}

void consumesConditionalJumpOperand() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto result = heap.newInstance({}, 0);
    const std::array code{
        literalAt(0), literalAt(1), longJumpIfFalse, std::byte{0}, returnTop,
    };

    for (const auto condition : std::array{objects.trueObject, objects.falseObject}) {
        const auto method = heap.newCompiledMethod({}, std::array{result, condition}, code);
        expectResult(heap, method, result, "JumpIfFalse must pop its condition on either path");
    }
}

void rejectsInvalidConditionalJumps() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const std::array jumpToNext{literalAt(0), longJumpIfFalse, std::byte{0}, returnTop};
    const std::array jumpToEnd{literalAt(0), std::byte{0x98}, returnTop};
    const std::array jumpPastEnd{literalAt(0), std::byte{0x99}, returnTop};

    expectFailure(heap, std::array{longJumpIfFalse}, "JumpIfFalse requires a jump offset");
    expectFailure(heap, std::array{longJumpIfFalse, std::byte{0}, returnTop},
                  "JumpIfFalse requires a condition on the stack");
    expectFailure(heap, jumpToEnd, "JumpIfFalse target out of range", std::array{objects.falseObject});
    expectFailure(heap, jumpPastEnd, "JumpIfFalse target out of range", std::array{objects.falseObject});
    expectFailure(heap, jumpToNext, "JumpIfFalse requires a Boolean condition", std::array{objects.nilObject});
    expectFailure(heap, jumpToNext, "JumpIfFalse requires a Boolean condition", std::array{Oop{}});
}

void jumpsBackwardsAndReturnsSmallInteger() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto answer = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto decoy = heap.newSmallInteger(objects.smallIntegerClass, 99);

    constexpr std::array code{
        std::byte{0x21}, std::byte{0x99}, // Skip the return of 42 on first entry.
        std::byte{0x20}, std::byte{0x7C}, // Return literal 0 at offset 2.
        std::byte{0xA3}, std::byte{0xFC}, // Jump from offset 6 back to offset 2.
        std::byte{0x22}, std::byte{0x7C}, // Fall-through would return 99.
    };
    const auto method = heap.newCompiledMethod({}, std::array{answer, objects.falseObject, decoy}, code);

    const auto result = st80::executeMethod(heap, method);
    if (result != answer || heap.classOf(result) != objects.smallIntegerClass ||
        heap.smallIntegerValue(result) != 42) {
        throw std::runtime_error("Expected a backward long jump to return SmallInteger 42");
    }
}

void jumpsForwardAndPreservesStack() {
    Heap heap;
    const auto answer = heap.newInstance({}, 0);
    const auto decoy = heap.newInstance({}, 0);
    constexpr std::array code{
        std::byte{0x20},
        std::byte{0xA4}, std::byte{0x02}, // Skip the decoy push and return.
        std::byte{0x21}, std::byte{0x7C},
        std::byte{0x7C},
    };
    const auto method = heap.newCompiledMethod({}, std::array{answer, decoy}, code);

    expectResult(heap, method, answer, "A forward long jump must leave the stack unchanged");
}

void rejectsInvalidLongJumps() {
    Heap heap;
    constexpr auto targetOutOfRange = "LongJump target out of range";

    expectFailure(heap, std::array{std::byte{0xA4}}, "LongJump requires a jump offset");
    expectFailure(heap, std::array{std::byte{0xA3}, std::byte{0xFD}, returnTop}, targetOutOfRange);
    expectFailure(heap, std::array{std::byte{0xA4}, std::byte{0x01}, returnTop}, targetOutOfRange);
    expectFailure(heap, std::array{std::byte{0xA4}, std::byte{0x02}, returnTop}, targetOutOfRange);
}

void rejectsInvalidEntryBytecode() {
    Heap heap;
    const std::array literals{heap.newInstance({}, 0), heap.newInstance({}, 0)};

    expectFailure(heap, std::array{extendedPush}, "Extended push requires a descriptor");
    expectFailure(heap, std::array{extendedPush, std::byte{0xC0}}, "Unsupported extended push type");
    expectFailure(heap, std::array{literalAt(2), returnTop}, "Literal index out of range", literals);
    expectFailure(heap, returnArgument, "Temporary index out of range");
    expectFailure(heap, returnReceiver, "PushReceiver requires a receiver");
    expectFailure(heap, returnFirstField, "PushField requires a receiver");
    expectFailure(heap, std::array{popTop}, "PopTop requires a value on the stack");
    expectFailure(heap, std::array{std::byte{0x88}}, "DuplicateTop requires a value on the stack");
    expectFailure(heap, std::array{returnTop}, "ReturnTop requires a value on the stack");
    expectFailure(heap, std::array{std::byte{0xff}}, "Unknown opcode");
    expectFailure(heap, std::array{literalAt(0)}, "Method ended without ReturnTop", literals);
}

void initializesTemporariesToNilAndPopsStoredValue() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto initialized = heap.newCompiledMethod({}, {}, returnArgument, 0, 1);
    expectResult(heap, initialized, objects.nilObject, "An unread temporary must start at nil");

    const auto value = heap.newInstance({}, 0);
    constexpr std::array storeAndReturn{
        std::byte{0x10}, std::byte{0x20}, std::byte{0x68}, std::byte{0x7C},
    };
    const auto method = heap.newCompiledMethod({}, std::array{value}, storeAndReturn, 0, 1);
    expectResult(heap, method, objects.nilObject, "Store-and-pop must remove the stored value from the stack");
}

void rejectsInvalidTemporaryStores() {
    Heap heap;
    expectFailure(heap, std::array{std::byte{0x68}}, "Temporary index out of range");
    expectFailure(heap, std::array{std::byte{0x68}}, "StoreAndPopTemporary requires a value on the stack", {}, 1);
    expectFailure(heap, std::array{std::byte{0x82}}, "Extended store and pop requires a descriptor");
    expectFailure(heap, std::array{std::byte{0x82}, std::byte{0x80}}, "Unsupported extended store and pop type");
}

void dispatchesOnCurrentReceiverClass() {
    Heap heap;
    const auto firstClass = heap.newInstance({}, 0);
    const auto secondClass = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(firstClass, 0);
    const auto firstResult = heap.newInstance({}, 0);
    const auto secondResult = heap.newInstance({}, 0);
    const auto firstMethod = heap.newCompiledMethod({}, std::array{firstResult}, returnLiteral);
    const auto secondMethod = heap.newCompiledMethod({}, std::array{secondResult}, returnLiteral);
    heap.installMethod(firstClass, selector, firstMethod);
    heap.installMethod(secondClass, selector, secondMethod);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);

    expectResult(heap, caller, firstResult, "Send must return the first class's method result");

    // Reuse the same caller and selector to isolate the effect of changing the receiver's class.
    heap.setClass(receiver, secondClass);
    expectResult(heap, caller, secondResult, "Send must use the receiver's current class");
}

void rejectsInvalidSends() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto selector = heap.newInstance({}, 0);
    const std::array literals{receiver, selector};

    expectFailure(heap, std::array{sendUnaryAt(2)}, "Literal index out of range", literals);
    expectFailure(heap, std::array{sendUnaryAt(0)},
                  "SendUnary requires a receiver on the stack", std::array{selector});
    expectFailure(heap, sendUnaryAndReturn, "Message not understood", literals);
    expectFailure(heap, std::array{literalAt(0), sendOneAt(1)},
                  "SendOne requires a receiver and an argument on the stack", literals);
}

void rejectsMalformedExtendedSends() {
    Heap heap;

    expectFailure(heap, std::array{extendedSend}, "Send requires a descriptor");
    expectFailure(heap, std::array{doubleExtendedSend}, "Send requires an argument count");
    expectFailure(heap, std::array{doubleExtendedSend, std::byte{0}}, "Send requires a selector index");
    expectFailure(heap, std::array{extendedSend, std::byte{0x40}}, "Unsupported send argument count");
    expectFailure(heap, std::array{doubleExtendedSend, std::byte{2}, std::byte{0}},
                  "Unsupported send argument count");
}

void sendsWithExtendedSelectorIndices() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto unarySelector = heap.newInstance({}, 0);
    const auto oneArgumentSelector = heap.newInstance({}, 0);
    const auto unaryMethod = heap.newCompiledMethod({}, {}, returnReceiver);
    const auto oneArgumentMethod = heap.newCompiledMethod({}, {}, returnArgument);
    heap.installMethod(klass, unarySelector, unaryMethod);
    heap.installMethod(klass, oneArgumentSelector, oneArgumentMethod);

    std::array<Oop, 256> literals{};
    literals[0] = receiver;
    literals[1] = argument;
    literals[30] = oneArgumentSelector;
    literals[31] = unarySelector;
    literals[254] = unarySelector;
    literals[255] = oneArgumentSelector;
    constexpr std::array packedUnary{literalAt(0), extendedSend, std::byte{0x1F}, returnTop};
    constexpr std::array packedOne{literalAt(0), literalAt(1), extendedSend, std::byte{0x3E}, returnTop};
    constexpr std::array doubleUnary{literalAt(0), doubleExtendedSend, std::byte{0}, std::byte{254}, returnTop};
    constexpr std::array doubleOne{
        literalAt(0), literalAt(1), doubleExtendedSend, std::byte{1}, std::byte{255}, returnTop,
    };

    const auto packedUnaryCaller = heap.newCompiledMethod({}, literals, packedUnary);
    const auto packedOneCaller = heap.newCompiledMethod({}, literals, packedOne);
    const auto doubleUnaryCaller = heap.newCompiledMethod({}, literals, doubleUnary);
    const auto doubleOneCaller = heap.newCompiledMethod({}, literals, doubleOne);
    expectResult(heap, packedUnaryCaller, receiver, "Packed send must read its unary selector from slot 31");
    expectResult(heap, packedOneCaller, argument, "Packed send must read one argument and selector slot 30");
    expectResult(heap, doubleUnaryCaller, receiver, "Double extended unary send must read selector slot 254");
    expectResult(heap, doubleOneCaller, argument, "Double extended send must read one argument and slot 255");
}

void yourselfReturnsEachReceiver() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto yourselfSelector = heap.newInstance({}, 0);
    const auto yourselfMethod = heap.newCompiledMethod({}, {}, returnReceiver);
    heap.installMethod(klass, yourselfSelector, yourselfMethod);

    const std::array receivers{heap.newInstance(klass, 0), heap.newInstance(klass, 0)};
    for (const auto receiver : receivers) {
        const auto caller = heap.newCompiledMethod(
            {}, std::array{receiver, yourselfSelector}, sendUnaryAndReturn);
        expectResult(heap, caller, receiver, "Yourself must return the receiver of each send");
    }
}

void passesTerminalInputToNestedSend() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto selector = heap.newInstance({}, 0);
    const std::array code{pushReceiver, sendUnaryAt(0), returnTop};
    const auto method = heap.newCompiledMethod({}, std::array{objects.nextByteSelector}, code);
    heap.installMethod(heap.classOf(objects.standardInput), selector, method);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{objects.standardInput, selector}, sendUnaryAndReturn);
    std::istringstream stream{"nested input\n"};
    const st80::TerminalInput input{stream, objects.smallIntegerClass, objects.nilObject};

    const auto byte = st80::executeMethod(heap, caller, input);
    if (heap.smallIntegerValue(byte) != 'n') {
        throw std::runtime_error("A nested send must use the caller's terminal input");
    }
}

void passesTerminalStreamsToNestedSends() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto selector = heap.newInstance({}, 0);
    constexpr std::array code{pushReceiver, literalAt(0), sendUnaryAt(1), sendOneAt(2), returnTop};
    const auto method = heap.newCompiledMethod(
        {}, std::array{objects.standardInput, objects.nextByteSelector, objects.nextPutByteSelector}, code);
    heap.installMethod(heap.classOf(objects.standardOutput), selector, method);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{objects.standardOutput, selector}, sendUnaryAndReturn);

    std::istringstream stream{"xy"};
    const st80::TerminalInput input{stream, objects.smallIntegerClass, objects.nilObject};
    std::ostringstream output;
    const auto result = st80::executeMethod(heap, caller, input, output);
    if (heap.smallIntegerValue(result) != 'x' || output.str() != "x" || stream.peek() != 'y') {
        throw std::runtime_error("Nested sends must share the caller's input and output streams");
    }
}

void readsUntilLineFeedOrEndOfInput() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto lineFeed = heap.newSmallInteger(objects.smallIntegerClass, 10);
    constexpr std::array code{
        std::byte{0x20}, std::byte{0x21}, std::byte{0xD2}, // Push the buffer and read the next byte.
        std::byte{0x88}, std::byte{0x23}, std::byte{0xE4}, // Test a copy with == nil.
        std::byte{0x9A}, // Skip the return if there is another byte.
        std::byte{0x87}, std::byte{0xD7}, std::byte{0x7C}, // Drop nil and return contents.
        std::byte{0x88}, std::byte{0x25}, std::byte{0xE6}, // Test a copy with = 10.
        std::byte{0x9A}, // Skip the return if the byte is not a line feed.
        std::byte{0x87}, std::byte{0xD7}, std::byte{0x7C}, // Drop the line feed and return contents.
        std::byte{0xE8}, std::byte{0x87}, // Send nextPutByte: and discard its result.
        std::byte{0xA3}, std::byte{0xEB}, // Jump back 21 bytes to the start.
    };
    using Traits = std::istringstream::traits_type;
    constexpr std::array cases{
        std::pair{"x\nrest", Traits::to_int_type('r')},
        std::pair{"x", Traits::eof()},
    };

    for (const auto& [source, expectedNext] : cases) {
        const auto buffer = heap.newByteWriteBuffer(objects.byteWriteBufferClass, objects.stringClass);
        const std::array literals{buffer, objects.standardInput, objects.nextByteSelector, objects.nilObject,
                                  objects.identitySelector, lineFeed, objects.equalitySelector,
                                  objects.contentsSelector, objects.nextPutByteSelector};
        const auto method = heap.newCompiledMethod({}, literals, code);
        std::istringstream stream{source};
        const st80::TerminalInput input{stream, objects.smallIntegerClass, objects.nilObject};

        const auto result = st80::executeMethod(heap, method, input);
        if (heap.classOf(result) != objects.stringClass || heap.stringValue(result) != "x") {
            throw std::runtime_error("Expected the loop to return the Smalltalk String x");
        }
        if (stream.peek() != expectedNext) {
            throw std::runtime_error("Expected the loop to stop reading at the line feed or end of input");
        }
    }
}

void valueReturnsEachReceiversFirstField() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto valueSelector = heap.newInstance({}, 0);
    const auto valueMethod = heap.newCompiledMethod({}, {}, returnFirstField);
    heap.installMethod(klass, valueSelector, valueMethod);

    const auto firstReceiver = heap.newInstance(klass, 1);
    const auto secondReceiver = heap.newInstance(klass, 1);
    const auto firstValue = heap.newInstance({}, 0);
    const auto secondValue = heap.newInstance({}, 0);
    heap.fields(firstReceiver)[0] = firstValue;
    heap.fields(secondReceiver)[0] = secondValue;

    const auto firstCaller = heap.newCompiledMethod(
        {}, std::array{firstReceiver, valueSelector}, sendUnaryAndReturn);
    const auto secondCaller = heap.newCompiledMethod(
        {}, std::array{secondReceiver, valueSelector}, sendUnaryAndReturn);
    expectResult(heap, firstCaller, firstValue, "Value must read field 0 of the first receiver");
    expectResult(heap, secondCaller, secondValue, "Value must read field 0 of the second receiver");
}

void rejectsInvalidFieldAccess() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 1);
    const auto selector = heap.newInstance({}, 0);
    const std::array literals{receiver, selector};

    const std::array outOfRangeCode{std::byte{0x01}, returnTop};
    const auto outOfRange = heap.newCompiledMethod({}, {}, outOfRangeCode);
    heap.installMethod(klass, selector, outOfRange);
    expectFailure(heap, sendUnaryAndReturn, "Field index out of range", literals);
}

void pushesExtendedLiteral() {
    Heap heap;
    const auto value = heap.newInstance({}, 0);
    std::array<Oop, 64> literals{};
    literals[63] = value;
    constexpr std::array code{extendedPush, std::byte{0xBF}, returnTop};
    const auto method = heap.newCompiledMethod({}, literals, code);

    expectResult(heap, method, value, "Extended literal push must read slot 63");
}

void pushesExtendedReceiverField() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 64);
    const auto value = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    heap.fields(receiver)[63] = value;
    constexpr std::array code{extendedPush, std::byte{0x3F}, returnTop};
    const auto method = heap.newCompiledMethod({}, {}, code);
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);

    expectResult(heap, caller, value, "Extended field push must read field 63 of the receiver");
}

void pushesExtendedArgument() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    constexpr std::array code{extendedPush, std::byte{0x40}, returnTop};
    const auto method = heap.newCompiledMethod({}, {}, code);
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, argument, selector}, sendOneAndReturn);

    expectResult(heap, caller, argument, "Extended argument push must read the first argument");
}

void passesArgumentToBytecode() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);

    // The callee has no literals. The echoed value must come from the caller's argument.
    const auto method = heap.newCompiledMethod({}, {}, returnArgument);
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{receiver, argument, selector}, sendOneAndReturn);

    expectResult(heap, caller, argument, "SendOne must return the argument read by the called method");
}

void replacesSendOperandsWithResult() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto method = heap.newCompiledMethod({}, {}, returnArgument);
    heap.installMethod(klass, selector, method);

    // The second send would have enough operands if the first send left either operand behind.
    const std::array code{literalAt(0), literalAt(1), sendOneAt(2), sendOneAt(2), returnTop};
    expectFailure(heap, code, "SendOne requires a receiver and an argument on the stack",
                  std::array{receiver, argument, selector});
}

void fallsBackForUnknownPrimitive() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto fallbackResult = heap.newInstance({}, 0);
    const auto method = heap.newCompiledMethod({}, std::array{fallbackResult}, returnLiteral, 999);
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);

    expectResult(heap, caller, fallbackResult, "An unknown primitive must fall back to bytecode");
}

void preservesArgumentForPrimitiveFallback() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);

    // The argument makes the class primitive inapplicable. The fallback still needs to read it.
    const auto method = heap.newCompiledMethod(
        {}, {}, returnArgument, std::to_underlying(st80::Primitive::objectClass));
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{receiver, argument, selector}, sendOneAndReturn);

    expectResult(heap, caller, argument, "A failed primitive must preserve arguments for the fallback");
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"returnsSmallIntegerFromBlueBookLiteralBytecode", returnsSmallIntegerFromBlueBookLiteralBytecode},
        TestCase{"returnsTopLiteral", returnsTopLiteral},
        TestCase{"discardsOnlyTopValue", discardsOnlyTopValue},
        TestCase{"duplicatesTopLiteralByIdentity", duplicatesTopLiteralByIdentity},
        TestCase{"jumpsOnlyForFalse", jumpsOnlyForFalse},
        TestCase{"jumpsWithLongConditionalOffset", jumpsWithLongConditionalOffset},
        TestCase{"consumesConditionalJumpOperand", consumesConditionalJumpOperand},
        TestCase{"rejectsInvalidConditionalJumps", rejectsInvalidConditionalJumps},
        TestCase{"jumpsBackwardsAndReturnsSmallInteger", jumpsBackwardsAndReturnsSmallInteger},
        TestCase{"jumpsForwardAndPreservesStack", jumpsForwardAndPreservesStack},
        TestCase{"rejectsInvalidLongJumps", rejectsInvalidLongJumps},
        TestCase{"rejectsInvalidEntryBytecode", rejectsInvalidEntryBytecode},
        TestCase{"initializesTemporariesToNilAndPopsStoredValue", initializesTemporariesToNilAndPopsStoredValue},
        TestCase{"rejectsInvalidTemporaryStores", rejectsInvalidTemporaryStores},
        TestCase{"dispatchesOnCurrentReceiverClass", dispatchesOnCurrentReceiverClass},
        TestCase{"rejectsInvalidSends", rejectsInvalidSends},
        TestCase{"rejectsMalformedExtendedSends", rejectsMalformedExtendedSends},
        TestCase{"sendsWithExtendedSelectorIndices", sendsWithExtendedSelectorIndices},
        TestCase{"yourselfReturnsEachReceiver", yourselfReturnsEachReceiver},
        TestCase{"passesTerminalInputToNestedSend", passesTerminalInputToNestedSend},
        TestCase{"passesTerminalStreamsToNestedSends", passesTerminalStreamsToNestedSends},
        TestCase{"readsUntilLineFeedOrEndOfInput", readsUntilLineFeedOrEndOfInput},
        TestCase{"valueReturnsEachReceiversFirstField", valueReturnsEachReceiversFirstField},
        TestCase{"rejectsInvalidFieldAccess", rejectsInvalidFieldAccess},
        TestCase{"pushesExtendedLiteral", pushesExtendedLiteral},
        TestCase{"pushesExtendedReceiverField", pushesExtendedReceiverField},
        TestCase{"pushesExtendedArgument", pushesExtendedArgument},
        TestCase{"passesArgumentToBytecode", passesArgumentToBytecode},
        TestCase{"replacesSendOperandsWithResult", replacesSendOperandsWithResult},
        TestCase{"fallsBackForUnknownPrimitive", fallsBackForUnknownPrimitive},
        TestCase{"preservesArgumentForPrimitiveFallback", preservesArgumentForPrimitiveFallback},
    };
    return st80::test::runTests(argc, argv, cases);
}
