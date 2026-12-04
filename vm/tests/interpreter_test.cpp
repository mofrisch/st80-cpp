#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "test_runner.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using st80::Heap;
using st80::Oop;
using st80::Opcode;

constexpr auto pushLiteral = static_cast<std::byte>(Opcode::pushLiteral);
constexpr auto pushArgument = static_cast<std::byte>(Opcode::pushArgument);
constexpr auto pushReceiver = static_cast<std::byte>(Opcode::pushReceiver);
constexpr auto pushField = static_cast<std::byte>(Opcode::pushField);
constexpr auto sendUnary = static_cast<std::byte>(Opcode::sendUnary);
constexpr auto sendOne = static_cast<std::byte>(Opcode::sendOne);
constexpr auto returnTop = static_cast<std::byte>(Opcode::returnTop);

constexpr std::array returnLiteral{pushLiteral, std::byte{0}, returnTop};
constexpr std::array returnArgument{pushArgument, std::byte{0}, returnTop};
constexpr std::array returnReceiver{pushReceiver, returnTop};
constexpr std::array returnFirstField{pushField, std::byte{0}, returnTop};
constexpr std::array sendUnaryAndReturn{pushLiteral, std::byte{0}, sendUnary, std::byte{1}, returnTop};
constexpr std::array sendOneAndReturn{pushLiteral, std::byte{0}, pushLiteral, std::byte{1},
                                      sendOne, std::byte{2}, returnTop};

void expectResult(const Heap& heap, Oop method, Oop expected, const char* message) {
    if (st80::executeMethod(heap, method) != expected) {
        throw std::runtime_error(message);
    }
}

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

void bootstrapsSmallIntegerYourself() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{integer, objects.yourselfSelector}, sendUnaryAndReturn);

    expectResult(heap, caller, integer, "42 yourself must return the original Oop");
}

void compilesSmallIntegerYourself() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, "42 yourself");
    const auto literals = heap.literals(method);

    if (!std::ranges::equal(heap.bytecodes(method), sendUnaryAndReturn)) {
        throw std::runtime_error("Expected bytecode for a unary send to the integer literal");
    }
    if (literals.size() != 2 || heap.smallIntegerValue(literals[0]) != 42 ||
        literals[1] != objects.yourselfSelector) {
        throw std::runtime_error("Expected 42 and the bootstrap yourself selector as literals");
    }
    expectResult(heap, method, literals[0], "Compiled 42 yourself must return literal 0 by identity");
}

void compilesBootstrapIntegerLiteral() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, " \t-42 \r\n");
    const auto literals = heap.literals(method);

    if (!std::ranges::equal(heap.bytecodes(method), returnLiteral) || literals.size() != 1 ||
        heap.smallIntegerValue(literals[0]) != -42) {
        throw std::runtime_error("Expected a method that returns the signed integer literal");
    }
    expectResult(heap, method, literals[0], "The bare integer expression must return literal 0");
}

void rejectsInvalidBootstrapExpressions() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array invalidExpressions{
        std::pair{"yourself", "Expected a decimal SmallInteger literal"},
        std::pair{"9223372036854775808", "SmallInteger literal out of range"},
        std::pair{"42 yourself yourself", "Expected yourself after the SmallInteger literal"},
    };

    for (const auto& [source, expectedError] : invalidExpressions) {
        try {
            static_cast<void>(st80::compileBootstrapExpression(heap, objects, source));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == expectedError) {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected compilation to fail for " + std::string{source});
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

void returnsClassFromPrimitive() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto fallbackResult = heap.newInstance({}, 0);

    // Give the fallback a distinct return value so the test can tell which path ran.
    const auto method = heap.newCompiledMethod({}, std::array{fallbackResult}, returnLiteral, 111);
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);

    expectResult(heap, caller, klass, "Primitive 111 must return the receiver's class");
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

    // The argument makes primitive 111 inapplicable. The fallback still needs to read it.
    const auto method = heap.newCompiledMethod({}, {}, returnArgument, 111);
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
        TestCase{"rejectsInvalidEntryBytecode", rejectsInvalidEntryBytecode},
        TestCase{"dispatchesOnCurrentReceiverClass", dispatchesOnCurrentReceiverClass},
        TestCase{"rejectsInvalidSends", rejectsInvalidSends},
        TestCase{"yourselfReturnsEachReceiver", yourselfReturnsEachReceiver},
        TestCase{"bootstrapsSmallIntegerYourself", bootstrapsSmallIntegerYourself},
        TestCase{"compilesSmallIntegerYourself", compilesSmallIntegerYourself},
        TestCase{"compilesBootstrapIntegerLiteral", compilesBootstrapIntegerLiteral},
        TestCase{"rejectsInvalidBootstrapExpressions", rejectsInvalidBootstrapExpressions},
        TestCase{"valueReturnsEachReceiversFirstField", valueReturnsEachReceiversFirstField},
        TestCase{"rejectsInvalidFieldAccess", rejectsInvalidFieldAccess},
        TestCase{"passesArgumentToBytecode", passesArgumentToBytecode},
        TestCase{"replacesSendOperandsWithResult", replacesSendOperandsWithResult},
        TestCase{"returnsClassFromPrimitive", returnsClassFromPrimitive},
        TestCase{"fallsBackForUnknownPrimitive", fallsBackForUnknownPrimitive},
        TestCase{"preservesArgumentForPrimitiveFallback", preservesArgumentForPrimitiveFallback},
    };
    return st80::test::runTests(argc, argv, cases);
}
