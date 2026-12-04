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
using st80::test::pushLiteral;
using st80::test::returnLiteral;
using st80::test::returnTop;
using st80::test::sendOne;
using st80::test::sendOneAndReturn;
using st80::test::sendUnary;
using st80::test::sendUnaryAndReturn;

constexpr auto pushArgument = static_cast<std::byte>(Opcode::pushArgument);
constexpr auto pushReceiver = static_cast<std::byte>(Opcode::pushReceiver);
constexpr auto pushField = static_cast<std::byte>(Opcode::pushField);
constexpr auto jumpIfFalse = static_cast<std::byte>(Opcode::jumpIfFalse);
constexpr auto popTop = static_cast<std::byte>(Opcode::popTop);

constexpr std::array returnArgument{pushArgument, std::byte{0}, returnTop};
constexpr std::array returnReceiver{pushReceiver, returnTop};
constexpr std::array returnFirstField{pushField, std::byte{0}, returnTop};

// Match the exact error so a fixture cannot pass by failing at an earlier instruction.
void expectFailure(Heap& heap, std::span<const std::byte> bytecodes, std::string_view message,
                   std::span<const Oop> literals = {}) {
    const auto method = heap.newCompiledMethod({}, literals, bytecodes);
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

void returnsTopLiteral() {
    Heap heap;
    const auto first = heap.newInstance({}, 0);
    const auto second = heap.newInstance({}, 0);
    const std::array code{pushLiteral, std::byte{0}, pushLiteral, std::byte{1}, returnTop};
    const auto method = heap.newCompiledMethod({}, std::array{first, second}, code);

    expectResult(heap, method, second, "Expected the last pushed literal");
}

void discardsOnlyTopValue() {
    Heap heap;
    const auto first = heap.newInstance({}, 0);
    const auto second = heap.newInstance({}, 0);
    const std::array code{pushLiteral, std::byte{0}, pushLiteral, std::byte{1}, popTop, returnTop};
    const auto method = heap.newCompiledMethod({}, std::array{first, second}, code);

    expectResult(heap, method, first, "PopTop must leave the preceding value on the stack");
}

void jumpsOnlyForFalse() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto trueResult = heap.newInstance({}, 0);
    const auto falseResult = heap.newInstance({}, 0);

    // The offset skips the three bytes of the fall-through path.
    const std::array code{
        pushLiteral, std::byte{0}, jumpIfFalse, std::byte{3},
        pushLiteral, std::byte{1}, returnTop,
        pushLiteral, std::byte{2}, returnTop,
    };
    const auto trueMethod = heap.newCompiledMethod(
        {}, std::array{objects.trueObject, trueResult, falseResult}, code);
    const auto falseMethod = heap.newCompiledMethod(
        {}, std::array{objects.falseObject, trueResult, falseResult}, code);

    expectResult(heap, trueMethod, trueResult, "A true condition must continue at the next instruction");
    expectResult(heap, falseMethod, falseResult, "A false condition must jump forward by the offset");
}

void consumesConditionalJumpOperand() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto result = heap.newInstance({}, 0);
    const std::array code{
        pushLiteral, std::byte{0}, pushLiteral, std::byte{1},
        jumpIfFalse, std::byte{0}, returnTop,
    };

    for (const auto condition : std::array{objects.trueObject, objects.falseObject}) {
        const auto method = heap.newCompiledMethod({}, std::array{result, condition}, code);
        expectResult(heap, method, result, "JumpIfFalse must pop its condition on either path");
    }
}

void rejectsInvalidConditionalJumps() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const std::array jumpToNext{pushLiteral, std::byte{0}, jumpIfFalse, std::byte{0}, returnTop};
    const std::array jumpToEnd{pushLiteral, std::byte{0}, jumpIfFalse, std::byte{1}, returnTop};
    const std::array jumpPastEnd{pushLiteral, std::byte{0}, jumpIfFalse, std::byte{2}, returnTop};

    expectFailure(heap, std::array{jumpIfFalse}, "JumpIfFalse requires a jump offset");
    expectFailure(heap, std::array{jumpIfFalse, std::byte{0}, returnTop},
                  "JumpIfFalse requires a condition on the stack");
    expectFailure(heap, jumpToEnd, "JumpIfFalse target out of range", std::array{objects.falseObject});
    expectFailure(heap, jumpPastEnd, "JumpIfFalse target out of range", std::array{objects.falseObject});
    expectFailure(heap, jumpToNext, "JumpIfFalse requires a Boolean condition", std::array{objects.nilObject});
    expectFailure(heap, jumpToNext, "JumpIfFalse requires a Boolean condition", std::array{Oop{}});
}

void rejectsInvalidEntryBytecode() {
    Heap heap;
    const std::array literals{heap.newInstance({}, 0), heap.newInstance({}, 0)};

    expectFailure(heap, std::array{pushLiteral}, "PushLiteral requires a literal index");
    expectFailure(heap, std::array{pushLiteral, std::byte{2}, returnTop}, "Literal index out of range",
                  literals);
    expectFailure(heap, std::array{pushArgument}, "PushArgument requires an argument index");
    expectFailure(heap, returnArgument, "Argument index out of range");
    expectFailure(heap, returnReceiver, "PushReceiver requires a receiver");
    expectFailure(heap, returnFirstField, "PushField requires a receiver");
    expectFailure(heap, std::array{popTop}, "PopTop requires a value on the stack");
    expectFailure(heap, std::array{returnTop}, "ReturnTop requires a value on the stack");
    expectFailure(heap, std::array{std::byte{0xff}}, "Unknown opcode");
    expectFailure(heap, std::array{pushLiteral, std::byte{0}}, "Method ended without ReturnTop",
                  literals);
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

    expectFailure(heap, std::array{sendUnary}, "SendUnary requires a selector index");
    expectFailure(heap, std::array{sendUnary, std::byte{0}},
                  "SendUnary requires a receiver on the stack", std::array{selector});
    expectFailure(heap, sendUnaryAndReturn, "Message not understood", literals);
    expectFailure(heap, std::array{sendOne}, "SendOne requires a selector index");
    expectFailure(heap, std::array{pushLiteral, std::byte{0}, sendOne, std::byte{1}},
                  "SendOne requires a receiver and an argument on the stack", literals);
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
    const std::array code{pushReceiver, sendUnary, std::byte{0}, returnTop};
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

    const auto missingIndex = heap.newCompiledMethod({}, {}, std::array{pushField});
    heap.installMethod(klass, selector, missingIndex);
    expectFailure(heap, sendUnaryAndReturn, "PushField requires a field index", literals);

    const std::array outOfRangeCode{pushField, std::byte{1}, returnTop};
    const auto outOfRange = heap.newCompiledMethod({}, {}, outOfRangeCode);
    heap.installMethod(klass, selector, outOfRange);
    expectFailure(heap, sendUnaryAndReturn, "Field index out of range", literals);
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
    const std::array code{pushLiteral, std::byte{0}, pushLiteral, std::byte{1}, sendOne, std::byte{2},
                          sendOne, std::byte{2}, returnTop};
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
        TestCase{"returnsTopLiteral", returnsTopLiteral},
        TestCase{"discardsOnlyTopValue", discardsOnlyTopValue},
        TestCase{"jumpsOnlyForFalse", jumpsOnlyForFalse},
        TestCase{"consumesConditionalJumpOperand", consumesConditionalJumpOperand},
        TestCase{"rejectsInvalidConditionalJumps", rejectsInvalidConditionalJumps},
        TestCase{"rejectsInvalidEntryBytecode", rejectsInvalidEntryBytecode},
        TestCase{"dispatchesOnCurrentReceiverClass", dispatchesOnCurrentReceiverClass},
        TestCase{"rejectsInvalidSends", rejectsInvalidSends},
        TestCase{"yourselfReturnsEachReceiver", yourselfReturnsEachReceiver},
        TestCase{"passesTerminalInputToNestedSend", passesTerminalInputToNestedSend},
        TestCase{"valueReturnsEachReceiversFirstField", valueReturnsEachReceiversFirstField},
        TestCase{"rejectsInvalidFieldAccess", rejectsInvalidFieldAccess},
        TestCase{"passesArgumentToBytecode", passesArgumentToBytecode},
        TestCase{"replacesSendOperandsWithResult", replacesSendOperandsWithResult},
        TestCase{"fallsBackForUnknownPrimitive", fallsBackForUnknownPrimitive},
        TestCase{"preservesArgumentForPrimitiveFallback", preservesArgumentForPrimitiveFallback},
    };
    return st80::test::runTests(argc, argv, cases);
}
