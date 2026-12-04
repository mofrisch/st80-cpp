#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter_test_support.hpp"
#include "primitives.hpp"
#include "test_runner.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using st80::Heap;
using st80::test::expectResult;
using st80::test::pushLiteral;
using st80::test::returnLiteral;
using st80::test::returnTop;
using st80::test::sendOneAndReturn;
using st80::test::sendUnary;
using st80::test::sendUnaryAndReturn;

constexpr auto jumpIfFalse = static_cast<std::byte>(st80::Opcode::jumpIfFalse);
constexpr std::array ifTrueAndReturn{
    pushLiteral, std::byte{0}, jumpIfFalse, std::byte{3},
    pushLiteral, std::byte{1}, returnTop, pushLiteral, std::byte{2}, returnTop,
};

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

void compilesSmallIntegerAddition() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, "1 + 2");
    const auto literals = heap.literals(method);

    if (!std::ranges::equal(heap.bytecodes(method), sendOneAndReturn)) {
        throw std::runtime_error("Expected bytecode for a binary send to the integer literal");
    }
    if (literals.size() != 3 || heap.smallIntegerValue(literals[0]) != 1 ||
        heap.smallIntegerValue(literals[1]) != 2 || literals[2] != objects.additionSelector) {
        throw std::runtime_error("Expected 1, 2 and the bootstrap addition selector as literals");
    }

    const auto result = st80::executeMethod(heap, method);
    if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != 3) {
        throw std::runtime_error("Compiled 1 + 2 must return a SmallInteger with the value 3");
    }

    const auto signedMethod = st80::compileBootstrapExpression(heap, objects, "1+-2");
    if (heap.smallIntegerValue(st80::executeMethod(heap, signedMethod)) != -1) {
        throw std::runtime_error("An adjacent negative operand must keep its sign");
    }
}

void compilesIfTrueWithTrueReceiver() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, "true ifTrue: [ 42 ]");

    if (!std::ranges::equal(heap.bytecodes(method), ifTrueAndReturn)) {
        throw std::runtime_error("Expected a conditional jump over the block body");
    }
    const auto result = st80::executeMethod(heap, method);
    if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != 42) {
        throw std::runtime_error("Compiled true ifTrue: [ 42 ] must return a SmallInteger with the value 42");
    }
}

void compilesIfTrueWithFalseReceiver() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, "false ifTrue: [ 42 ]");

    if (!std::ranges::equal(heap.bytecodes(method), ifTrueAndReturn)) {
        throw std::runtime_error("Expected a conditional jump over the block body");
    }
    const auto result = st80::executeMethod(heap, method);
    if (objects.nilObject == st80::Oop{} || result != objects.nilObject) {
        throw std::runtime_error("Compiled false ifTrue: [ 42 ] must return the bootstrap nil object");
    }
}

void rejectsInvalidBootstrapExpressions() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array invalidExpressions{
        std::pair{"yourself", "Expected a decimal SmallInteger literal"},
        std::pair{"42x", "Expected a decimal SmallInteger literal"},
        std::pair{"9223372036854775808", "SmallInteger literal out of range"},
        std::pair{"42 yourself yourself", "Expected yourself or + after the SmallInteger literal"},
        std::pair{"1 +", "Expected a decimal SmallInteger literal"},
        std::pair{"1 + 2.5", "Expected a decimal SmallInteger literal"},
        std::pair{"true", "Expected ifTrue: after the Boolean literal"},
        std::pair{"false yourself", "Expected ifTrue: after the Boolean literal"},
        std::pair{"true ifTrue: 42 ]", "Expected a bracketed block after ifTrue:"},
        std::pair{"false ifTrue: [ 42", "Expected a bracketed block after ifTrue:"},
        std::pair{"true ifTrue: []", "Expected a decimal SmallInteger literal"},
        std::pair{"false ifTrue: [ 42x ]", "Expected a decimal SmallInteger literal"},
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

void expectScannerByte(std::string_view source, std::int64_t expectedByte) {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto scanner = st80::loadBootstrapScanner(heap, objects, source);
    const auto input = heap.newString(objects.stringClass, "42");
    const auto caller = heap.newCompiledMethod(
        {}, std::array{scanner.receiver, input, scanner.firstByteOfSelector}, sendOneAndReturn);

    const auto result = st80::executeMethod(heap, caller);
    if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expectedByte) {
        throw std::runtime_error("Expected a SmallInteger byte value of " + std::to_string(expectedByte));
    }
}

std::string readSmalltalkSource(const char* path) {
    std::ifstream file{path};
    if (!file) {
        throw std::runtime_error("Could not open Smalltalk source file " + std::string{path});
    }
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

void loadsFirstByteOfFromSmalltalkSource() {
    expectScannerByte(readSmalltalkSource(ST80_SCANNER_SOURCE_PATH), 52);
}

void compilesScannerIndexFromSource() {
    expectScannerByte("firstByteOf: input\n    ^ input byteAt: 2", 50);
}

void rejectsInvalidBootstrapScannerSource() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr auto expectedMethod = "Expected firstByteOf: with an argument and a byteAt: return";
    constexpr std::array invalidMethods{
        std::pair{"scan: text\n    ^text byteAt: 1", expectedMethod},
        std::pair{"firstByteOf:", expectedMethod},
        std::pair{"firstByteOf: 1 ^1 byteAt: 1", expectedMethod},
        std::pair{"firstByteOf: self ^self byteAt: 1", expectedMethod},
        std::pair{"firstByteOf: text\n    text byteAt: 1", expectedMethod},
        std::pair{"firstByteOf: text\n    ^other byteAt: 1", expectedMethod},
        std::pair{"firstByteOf: text\n    ^text at: 1", expectedMethod},
        std::pair{"firstByteOf: text\n    ^text byteAt: nope", "Expected a decimal SmallInteger literal"},
    };

    for (const auto& [source, expectedError] : invalidMethods) {
        try {
            static_cast<void>(st80::loadBootstrapScanner(heap, objects, source));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == expectedError) {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected scanner loading to fail for " + std::string{source});
    }
}

void expectInputMethodByte(std::string_view source, const std::string& input,
                           std::int64_t expectedByte, std::span<const std::byte> expectedCode) {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto loaded = st80::loadBootstrapMethod(heap, objects, source);
    const auto method = heap.lookupMethod(heap.classOf(loaded.receiver), loaded.selector);
    if (!method || !std::ranges::equal(heap.bytecodes(*method), expectedCode)) {
        throw std::runtime_error("Expected a popTop between consecutive input reads");
    }

    std::istringstream stream{input};
    const st80::TerminalInput terminalInput{stream, objects.smallIntegerClass, objects.nilObject};
    const auto caller = heap.newCompiledMethod(
        {}, std::array{loaded.receiver, objects.standardInput, loaded.selector}, sendOneAndReturn);
    const auto result = st80::executeMethod(heap, caller, terminalInput);

    if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expectedByte) {
        throw std::runtime_error("Expected a SmallInteger byte value of " + std::to_string(expectedByte));
    }
    if (stream.peek() != std::istream::traits_type::eof()) {
        throw std::runtime_error("Expected the method to consume every input byte");
    }
}

void loadsSecondByteFromSmalltalkSource() {
    constexpr auto pushArgument = static_cast<std::byte>(st80::Opcode::pushArgument);
    constexpr auto popTop = static_cast<std::byte>(st80::Opcode::popTop);
    constexpr std::array bytecodes{
        pushArgument, std::byte{0}, sendUnary, std::byte{0}, popTop,
        pushArgument, std::byte{0}, sendUnary, std::byte{0}, returnTop,
    };
    expectInputMethodByte(readSmalltalkSource(ST80_SECOND_BYTE_SOURCE_PATH), "42", 50, bytecodes);
}

void compilesThreeInputStatements() {
    constexpr auto pushArgument = static_cast<std::byte>(st80::Opcode::pushArgument);
    constexpr auto popTop = static_cast<std::byte>(st80::Opcode::popTop);
    constexpr std::array bytecodes{
        pushArgument, std::byte{0}, sendUnary, std::byte{0}, popTop,
        pushArgument, std::byte{0}, sendUnary, std::byte{0}, popTop,
        pushArgument, std::byte{0}, sendUnary, std::byte{0}, returnTop,
    };
    constexpr std::string_view source =
        "thirdByteFrom: stream\n    stream nextByte.\n    stream nextByte.\n    ^stream nextByte.";
    expectInputMethodByte(source, "123", 51, bytecodes);
}

void rejectsInvalidBootstrapMethodSource() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::string_view expectedError = "Expected a one-argument method ending with a nextByte return";
    constexpr std::array invalidMethods{
        "2byteFrom: input\n    ^input nextByte",
        "secondByteFrom input\n    ^input nextByte",
        "secondByteFrom : input\n    ^input nextByte",
        "secondByteFrom:",
        "secondByteFrom: self\n    ^self nextByte",
        "secondByteFrom: input\n    ^other nextByte",
        "secondByteFrom: input\n    ^input yourself",
        "secondByteFrom: input\n    input nextByte\n    ^input nextByte",
        "secondByteFrom: input\n    input nextByte.",
        "secondByteFrom: input\n    ^input nextByte. input nextByte",
    };

    for (const auto* source : invalidMethods) {
        try {
            static_cast<void>(st80::loadBootstrapMethod(heap, objects, source));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == expectedError) {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected method loading to fail for " + std::string{source});
    }
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"compilesSmallIntegerYourself", compilesSmallIntegerYourself},
        TestCase{"compilesBootstrapIntegerLiteral", compilesBootstrapIntegerLiteral},
        TestCase{"compilesSmallIntegerAddition", compilesSmallIntegerAddition},
        TestCase{"compilesIfTrueWithTrueReceiver", compilesIfTrueWithTrueReceiver},
        TestCase{"compilesIfTrueWithFalseReceiver", compilesIfTrueWithFalseReceiver},
        TestCase{"rejectsInvalidBootstrapExpressions", rejectsInvalidBootstrapExpressions},
        TestCase{"loadsFirstByteOfFromSmalltalkSource", loadsFirstByteOfFromSmalltalkSource},
        TestCase{"compilesScannerIndexFromSource", compilesScannerIndexFromSource},
        TestCase{"rejectsInvalidBootstrapScannerSource", rejectsInvalidBootstrapScannerSource},
        TestCase{"loadsSecondByteFromSmalltalkSource", loadsSecondByteFromSmalltalkSource},
        TestCase{"compilesThreeInputStatements", compilesThreeInputStatements},
        TestCase{"rejectsInvalidBootstrapMethodSource", rejectsInvalidBootstrapMethodSource},
    };
    return st80::test::runTests(argc, argv, cases);
}
