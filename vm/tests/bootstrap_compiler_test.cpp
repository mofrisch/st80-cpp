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
#include <limits>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using st80::Heap;
using st80::test::expectResult;
using st80::test::returnLiteral;
using st80::test::returnTop;
using st80::test::sendOneAndReturn;
using st80::test::sendUnary;
using st80::test::sendUnaryAndReturn;

constexpr auto pushFirstArgument = std::byte{0x10};
constexpr auto popTop = std::byte{0x87};
constexpr std::array ifTrueAndReturn{
    std::byte{0x20}, std::byte{0xAC}, std::byte{0x03}, // Jump past the true path when false.
    std::byte{0x21}, std::byte{0xA4}, std::byte{0x01}, // Skip the nil literal when true.
    std::byte{0x22}, std::byte{0x7C},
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

void compilesBootstrapMethodStringLiterals() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array cases{
        std::pair{"text ^''", ""},
        std::pair{"text ^'a''b. ] '", "a'b. ] "},
    };
    for (const auto& [source, expected] : cases) {
        const auto [receiver, selector] = st80::loadBootstrapMethod(heap, objects, source);
        const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);
        const auto result = st80::executeMethod(heap, caller);
        if (heap.classOf(result) != objects.stringClass || heap.stringValue(result) != expected) {
            throw std::runtime_error("Expected the String literal to preserve its contents");
        }
    }
}

void rejectsUnterminatedBootstrapStringLiteral() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    try {
        static_cast<void>(st80::loadBootstrapMethod(heap, objects, "text ^'unterminated''"));
    } catch (const std::runtime_error& error) {
        if (std::string_view{error.what()} == "Unterminated String literal") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected the unterminated String literal to be rejected");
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
    static_cast<void>(heap.internSymbol("+-"));
    const auto signedMethodWithInternedSelector = st80::compileBootstrapExpression(heap, objects, "1+-2");
    if (heap.smallIntegerValue(st80::executeMethod(heap, signedMethodWithInternedSelector)) != -1) {
        throw std::runtime_error("Interned selectors must not change how an adjacent negative operand is read");
    }

    static_cast<void>(st80::loadQualifiedBootstrapMethod(heap, objects, "SmallInteger>>+- other ^other"));
    const auto binarySelector = st80::compileBootstrapExpression(heap, objects, "1 +- 2");
    const auto singletonOperand = st80::compileBootstrapExpression(heap, objects, "1 +-nil");
    if (heap.smallIntegerValue(st80::executeMethod(heap, binarySelector)) != 2 ||
        st80::executeMethod(heap, singletonOperand) != objects.nilObject) {
        throw std::runtime_error("A two-character selector must remain intact before a space or a singleton");
    }
}

void compilesGroupedAndChainedExpressions() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array cases{
        std::pair{"2 + 3 * 4", 20},
        std::pair{"2 + (3 * 4)", 14},
        std::pair{"((2 + 3) * (4 - 1)) yourself", 15},
        std::pair{"2 yourself yourself + 3 yourself * 4", 20},
        std::pair{"2*-3", -6},
        std::pair{"-7 // 3", -3},
        std::pair{"-7 \\\\ 3", 2},
        std::pair{"(3 < 5 ifTrue: [ 1 + 2 ]) * 2", 6},
        std::pair{"true ifTrue: [ 3 < 5 ifTrue: [ 1 + 2 ] ]", 3},
    };
    for (const auto& [source, expected] : cases) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        const auto result = st80::executeMethod(heap, method);
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expected) {
            throw std::runtime_error("Wrong SmallInteger result for " + std::string{source});
        }
    }
}

void compilesSendsToUnknownSelectors() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array expressions{
        std::pair{"42 unknownUnary", "unknownUnary"},
        std::pair{"42 ?? 1", "??"},
        std::pair{"42 unknownKeyword: 1 with: 2", "unknownKeyword:with:"},
        std::pair{"false ifTrue: [ 42 unknownInBlock ]", "unknownInBlock"},
    };
    constexpr std::array methods{
        std::pair{"test ^self unknownMethodUnary", "unknownMethodUnary"},
        std::pair{"test ^self %& 1", "%&"},
        std::pair{"test ^self unknownMethodKeyword: 1 with: 2", "unknownMethodKeyword:with:"},
        std::pair{"Integer>>test ^super unknownSuperUnary", "unknownSuperUnary"},
    };
    const auto expectSelectorLiteral = [&](st80::Oop method, std::string_view spelling) {
        const auto selector = heap.findSymbol(spelling);
        if (!selector || !std::ranges::contains(heap.literals(method), *selector)) {
            throw std::runtime_error("Expected a compiled send to retain selector " + std::string{spelling});
        }
    };
    for (const auto& [source, spelling] : expressions) {
        if (heap.findSymbol(spelling)) {
            throw std::runtime_error("Expected an uninterned selector for the expression fixture");
        }
        expectSelectorLiteral(st80::compileBootstrapExpression(heap, objects, source), spelling);
    }
    for (const auto& [source, spelling] : methods) {
        if (heap.findSymbol(spelling)) {
            throw std::runtime_error("Expected an uninterned selector for the method fixture");
        }
        const auto [receiver, selector] = st80::loadBootstrapMethod(heap, objects, source);
        expectSelectorLiteral(heap.lookupMethod(heap.classOf(receiver), selector).value(), spelling);
    }
}

void sendsCascadeMessagesToTheSameReceiver() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array cases{
        std::pair{"OrderedCollection new add: 2; add: 3; size", 2},
        std::pair{"1 + 2 * 3; + 4", 7},
        std::pair{"16r10 yourself + 2; quo: 3; - 1", 15},
        std::pair{"OrderedCollection new add: ((Array new: 1) at: 1 put: 5; first); first", 5},
        std::pair{"[ :input | (((input next) yourself; yourself) asciiValue * 100) + input next asciiValue ] "
                  "value: (ReadStream on: 'AB')", 6566},
    };
    for (const auto& [source, expected] : cases) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        const auto result = st80::executeMethod(heap, method);
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expected) {
            throw std::runtime_error("Wrong cascade result for " + std::string{source});
        }
    }

    const auto [receiver, selector] = st80::loadBootstrapMethod(
        heap, objects, "testCascade ^OrderedCollection new add: 42; add: 99; first");
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);
    if (heap.smallIntegerValue(st80::executeMethod(heap, caller)) != 42) {
        throw std::runtime_error("A cascade in a loaded method must return the last message's result");
    }
}

void compilesLiteralArraysWithStableIdentity() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto arrayClass = heap.findClass("Array").value();
    const auto method = st80::compileBootstrapExpression(
        heap, objects, "#(1 'can''t' $Z name (16r-FF \"keep nested literals together\" ()) nil #(#ready))");
    const auto array = st80::executeMethod(heap, method);
    if (heap.classOf(array) != arrayClass || heap.indexedSize(array) != 7 ||
        !std::ranges::contains(heap.literals(method), array)) {
        throw std::runtime_error("Expected the indexed Array to be a literal of the compiled method");
    }
    expectResult(heap, method, array, "Repeated evaluation must return the same literal Array");

    const auto elements = heap.fields(array);
    if (heap.smallIntegerValue(elements[0]) != 1 || heap.stringValue(elements[1]) != "can't" ||
        elements[2] != heap.characterObject('Z').value() || elements[3] != heap.internSymbol("name") ||
        elements[5] != heap.internSymbol("nil")) {
        throw std::runtime_error("An Array literal must preserve its number, String, Character, and Symbol");
    }
    const auto nested = elements[4];
    if (heap.classOf(nested) != arrayClass || heap.indexedSize(nested) != 2 ||
        heap.smallIntegerValue(heap.fields(nested)[0]) != -255) {
        throw std::runtime_error("Expected the nested Array to contain the signed radix integer");
    }
    const auto empty = heap.fields(nested)[1];
    if (heap.classOf(empty) != arrayClass || heap.indexedSize(empty) != 0) {
        throw std::runtime_error("Expected the nested empty Array literal");
    }
    const auto marked = elements[6];
    if (heap.classOf(marked) != arrayClass || heap.indexedSize(marked) != 1 ||
        heap.fields(marked)[0] != heap.internSymbol("ready")) {
        throw std::runtime_error("Explicitly marked nested Array and Symbol literals must also work");
    }

    const auto [receiver, selector] = st80::loadBootstrapMethod(heap, objects, "testLiteralArray ^#(tag (2r101010))");
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);
    const auto methodArray = st80::executeMethod(heap, caller);
    expectResult(heap, caller, methodArray, "A loaded method must reuse its literal Array on each send");
    const auto methodElements = heap.fields(methodArray);
    if (methodElements[0] != heap.internSymbol("tag") ||
        heap.smallIntegerValue(heap.fields(methodElements[1])[0]) != 42) {
        throw std::runtime_error("A loaded method must compile nested Array literals and their values");
    }

    std::string manyElements{"#("};
    for (unsigned index = 0; index < 70; ++index) {
        manyElements += "1 ";
    }
    manyElements += ")";
    const auto many = st80::compileBootstrapExpression(heap, objects, manyElements);
    if (heap.literals(many).size() != 1 || heap.indexedSize(st80::executeMethod(heap, many)) != 70) {
        throw std::runtime_error("An Array's elements must not use separate compiled-method literal slots");
    }
}

void compilesRadixIntegerLiterals() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array cases{
        std::pair{"2r101010", std::int64_t{42}},
        std::pair{"16r-FF", std::int64_t{-255}},
        std::pair{"-16rFF", std::int64_t{-255}},
        std::pair{"36rZ", std::int64_t{35}},
        std::pair{"16rFF+2r1", std::int64_t{256}},
        std::pair{"16r7FFFFFFFFFFFFFFF", std::numeric_limits<std::int64_t>::max()},
        std::pair{"16r-8000000000000000", std::numeric_limits<std::int64_t>::min()},
    };
    for (const auto& [source, expected] : cases) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        const auto result = st80::executeMethod(heap, method);
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expected) {
            throw std::runtime_error("Wrong radix integer result for " + std::string{source});
        }
    }

    const auto [receiver, selector] = st80::loadBootstrapMethod(heap, objects, "testRadix ^16r2A + 2r1");
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);
    if (heap.smallIntegerValue(st80::executeMethod(heap, caller)) != 43) {
        throw std::runtime_error("A loaded method must parse radix integers as ordinary numeric operands");
    }
}

void rejectsMalformedExtendedBootstrapSyntax() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array cases{
        "1; yourself",
        "1 yourself;",
        "1 yourself;; yourself",
        "1 yourself; yourself yourself",
        "#(1 (2 3)",
        "#(1 $",
        "#(1 #)",
        "#(-",
        "#(1 ])",
        "#(name:=1)",
        "1r0",
        "37r0",
        "999999999999999999999999999999rF",
        "2r102",
        "16r",
        "16r-",
        "-16r-FF",
        "16rff",
        "16rG",
        "16rFFFFFFFFFFFFFFFFF",
        "16r8000000000000000",
        "16r-8000000000000001",
        "2r1.1",
        "16r1.A",
        "| x | x := 1. x +",
        "1. . 2",
    };
    for (const auto* source : cases) {
        try {
            static_cast<void>(st80::compileBootstrapExpression(heap, objects, source));
        } catch (const st80::BootstrapSourceError&) {
            continue;
        }
        throw std::runtime_error("Expected extended syntax to be rejected for " + std::string{source});
    }

    const auto nested = std::string{"#("} + std::string(128, '(') + "0" + std::string(129, ')');
    try {
        static_cast<void>(st80::compileBootstrapExpression(heap, objects, nested));
    } catch (const st80::BootstrapSourceError& error) {
        if (std::string_view{error.what()} == "Array literal is nested too deeply") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected excessively nested Array syntax to be rejected");
}

void returnsTheReceiverAfterAnImplicitMethodReturn() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    st80::loadBootstrapClasses(heap, "Object subclass: #ImplicitExample instanceVariableNames: 'value'.");
    const auto klass = heap.findClass("ImplicitExample").value();
    const auto receiver = heap.instantiate(klass).value();
    const auto literal = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto selector = st80::loadQualifiedBootstrapMethod(
        heap, objects, "ImplicitExample>>storeExample: item value := item. value yourself");
    const auto method = heap.lookupMethod(klass, selector).value();
    if (heap.bytecodes(method).back() != std::byte{0x78}) {
        throw std::runtime_error("Expected the Blue Book return-receiver opcode at the end of the method");
    }
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, literal, selector}, sendOneAndReturn);
    if (st80::executeMethod(heap, caller) != receiver) {
        throw std::runtime_error("The method must return its receiver instead of the final expression");
    }
    if (heap.fields(receiver)[0] != literal) {
        throw std::runtime_error("Statements must execute before the implicit receiver return");
    }

    const auto guard = st80::loadQualifiedBootstrapMethod(
        heap, objects, "ImplicitExample>>valueIf: useValue (useValue == true) ifTrue: [ ^value ]");
    const auto taken = heap.newCompiledMethod({}, std::array{receiver, objects.trueObject, guard}, sendOneAndReturn);
    const auto skipped = heap.newCompiledMethod({}, std::array{receiver, objects.falseObject, guard}, sendOneAndReturn);
    expectResult(heap, taken, literal, "An explicit return must take precedence over the implicit return");
    expectResult(heap, skipped, receiver, "The untaken guard must reach the implicit return");

    const auto emptySelector = st80::loadQualifiedBootstrapMethod(heap, objects, "ImplicitExample>>emptyExample");
    const auto emptyCaller = heap.newCompiledMethod({}, std::array{receiver, emptySelector}, sendUnaryAndReturn);
    expectResult(heap, emptyCaller, receiver, "An empty method must return its receiver");
}

void compilesMultipleStatementsAsOneReplInput() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array cases{
        std::pair{"1 + 2. 40 + 2", 42},
        std::pair{"1 + 2. (42).", 42},
        std::pair{"^42", 42},
        std::pair{"| x | x := 6. x * 7.", 42},
        std::pair{"| x | x ← 6. x * 7", 42},
        std::pair{"| x | x := 41. x := x + 1", 42},
        std::pair{"| x block | x := 7. block := [ x + 1 ]. x := 41. block value", 42},
        std::pair{"| block | block := [ 6 * 7. \"comment after the period\" ]. block value", 42},
        std::pair{"true ifTrue: [ 14. 15 ]. 40 + 2", 42},
        std::pair{"true ifTrue: [ ^42 ]. 99", 42},
        std::pair{"| x | x := '.;'. \"Do not read . or ; as syntax here.\" x size", 2},
    };
    for (const auto& [source, expected] : cases) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        const auto result = st80::executeMethod(heap, method);
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expected) {
            throw std::runtime_error("Wrong result for the final statement in " + std::string{source});
        }
    }
    const auto trailingSpace = st80::compileBootstrapExpression(heap, objects, "1. $ ");
    expectResult(heap, trailingSpace, heap.characterObject(' ').value(),
                 "A Character literal must still consume trailing input whitespace");
    const auto emptyDoIt = st80::compileBootstrapExpression(heap, objects, "| unused |");
    expectResult(heap, emptyDoIt, objects.nilObject, "A do-it declaring only temporaries must return nil");
}

void compilesComparisonsAndSingletons() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const std::array cases{
        std::pair{"true", objects.trueObject},
        std::pair{"false yourself", objects.falseObject},
        std::pair{"nil yourself", objects.nilObject},
        std::pair{"3 < 5", objects.trueObject},
        std::pair{"2 + 3 > 5", objects.falseObject},
        std::pair{"5 <= 5", objects.trueObject},
        std::pair{"3 >= 5", objects.falseObject},
        std::pair{"(2 + 3) = 5", objects.trueObject},
        std::pair{"3 ~= 5", objects.trueObject},
        std::pair{"(3 < 5) == true", objects.trueObject},
        std::pair{"nil == nil", objects.trueObject},
        std::pair{"true = false", objects.falseObject},
        std::pair{"false ifTrue: [ 9223372036854775807 + 1 ]", objects.nilObject},
    };
    for (const auto& [source, expected] : cases) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        if (st80::executeMethod(heap, method) != expected) {
            throw std::runtime_error("Wrong singleton result for " + std::string{source});
        }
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
        std::pair{"9223372036854775808", "SmallInteger literal out of range"},
        std::pair{"1 +", "Expected a decimal SmallInteger literal"},
        std::pair{"1 +-", "Expected a decimal SmallInteger literal"},
        std::pair{"missing:=1", "Invalid bootstrap method"},
        std::pair{"42 unknownKeyword:", "Expected a decimal SmallInteger literal"},
        std::pair{"1 + 2.5", "Unexpected text after expression"},
        std::pair{"2 + (3 * 4", "Expected a closing parenthesis"},
        std::pair{"2 + ()", "Expected a decimal SmallInteger literal"},
        std::pair{"2 + 3)", "Unexpected text after expression"},
        std::pair{"#", "Expected a Symbol after #"},
        std::pair{"$", "Expected a character after $"},
        std::pair{"'unfinished", "Unterminated String literal"},
        std::pair{"true ifTrue: 42 ]", "Expected a bracketed block after ifTrue:"},
        std::pair{"false ifTrue: [ 42", "Expected a bracketed block after ifTrue:"},
        std::pair{"false ifTrue: [ 42 unknownKeyword: ]", "Expected a decimal SmallInteger literal"},
    };

    for (const auto& [source, expectedError] : invalidExpressions) {
        try {
            static_cast<void>(st80::compileBootstrapExpression(heap, objects, source));
        } catch (const st80::BootstrapSourceError& error) {
            if (std::string_view{error.what()} == expectedError) {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected compilation to fail for " + std::string{source});
    }
}

void characterLiteralsRequireTheCharacterTable() {
    Heap heap;
    try {
        static_cast<void>(st80::compileBootstrapExpression(heap, {}, "$A"));
    } catch (const st80::BootstrapSourceError& error) {
        if (std::string_view{error.what()} == "Character literals require a bootstrapped character table") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected a missing character table to be reported");
}

void validatesArrayLiteralStorage() {
    Heap heap;
    try {
        static_cast<void>(st80::compileBootstrapExpression(heap, {}, "#()"));
        throw std::runtime_error("Expected an Array literal to require its class");
    } catch (const st80::BootstrapSourceError& error) {
        if (std::string_view{error.what()} != "Array literals require a bootstrapped Array class") {
            throw;
        }
    }

    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, "#(-42 at:put: value)");
    const auto result = st80::executeMethod(heap, method);
    const auto fields = heap.fields(result);
    if (fields.size() != 3 || heap.smallIntegerValue(fields[0]) != -42 ||
        heap.stringValue(fields[1]) != "at:put:" || heap.stringValue(fields[2]) != "value") {
        throw std::runtime_error("Expected a signed Array element and separate keyword and unary Symbols");
    }

    std::string source = "#(";
    for (std::size_t index = 0; index < 65'535; ++index) {
        source += "0 ";
    }
    source += ')';
    try {
        static_cast<void>(st80::compileBootstrapExpression(heap, objects, source));
    } catch (const st80::BootstrapSourceError& error) {
        if (std::string_view{error.what()} == "Array literal exceeds the supported indexed size") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected an Array literal over the heap's index limit to be rejected");
}

void enforcesBootstrapExpressionLimits() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    std::string sum = "1";
    for (unsigned index = 0; index < 62; ++index) {
        sum += " + 1";
    }
    const auto sumMethod = st80::compileBootstrapExpression(heap, objects, sum);
    if (heap.smallIntegerValue(st80::executeMethod(heap, sumMethod)) != 63) {
        throw std::runtime_error("Expected a sum using all 64 literal slots");
    }

    std::string block = "false ifTrue: [ 1";
    for (unsigned index = 0; index < 1020; ++index) {
        block += " yourself";
    }
    const auto blockMethod = st80::compileBootstrapExpression(heap, objects, block + " ]");
    expectResult(heap, blockMethod, objects.nilObject, "A long false jump must skip the whole ifTrue: block");

    const std::array cases{
        std::pair{sum + " + 1", "Too many literals in bootstrap expression"},
        std::pair{block + " yourself ]", "ifTrue: block exceeds the Blue Book jump range"},
        std::pair{std::string(128, '(') + "1" + std::string(128, ')'), "Bootstrap expression is nested too deeply"},
    };
    for (const auto& [source, expected] : cases) {
        try {
            static_cast<void>(st80::compileBootstrapExpression(heap, objects, source));
        } catch (const st80::BootstrapSourceError& error) {
            if (std::string_view{error.what()} == expected) {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected the compiler to report an expression limit");
    }
}

void expectScannerByte(std::string_view source, std::int64_t expectedByte) {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto scanner = st80::loadBootstrapScanner(heap, objects, source);
    const auto method = heap.lookupMethod(heap.classOf(scanner.receiver), scanner.firstByteOfSelector);
    constexpr std::array bytecodes{
        std::byte{0x10}, std::byte{0x20}, std::byte{0xE1}, std::byte{0x7C},
    };
    if (!method || !std::ranges::equal(heap.bytecodes(*method), bytecodes)) {
        throw std::runtime_error("Expected a compact byteAt: send to the scanner argument");
    }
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
    expectScannerByte("firstByteOf: input\n    ^ input byteAt: 16r2", 50);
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
        std::pair{"firstByteOf: text\n    ^text byteAt: 1x", "Expected a complete SmallInteger literal"},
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
                           std::optional<std::int64_t> expectedByte, std::span<const std::byte> expectedCode,
                           std::istringstream::int_type expectedNext = std::istringstream::traits_type::eof()) {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto loaded = st80::loadBootstrapMethod(heap, objects, source);
    const auto method = heap.lookupMethod(heap.classOf(loaded.receiver), loaded.selector);
    if (!method || !std::ranges::equal(heap.bytecodes(*method), expectedCode)) {
        throw std::runtime_error("Expected the Blue Book bytecodes for the input method");
    }

    std::istringstream stream{input};
    const st80::TerminalInput terminalInput{stream, objects.smallIntegerClass, objects.nilObject};
    const auto caller = heap.newCompiledMethod(
        {}, std::array{loaded.receiver, objects.standardInput, loaded.selector}, sendOneAndReturn);
    const auto result = st80::executeMethod(heap, caller, terminalInput);

    if (expectedByte) {
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != *expectedByte) {
            throw std::runtime_error("Expected a SmallInteger byte value of " + std::to_string(*expectedByte));
        }
    } else if (result != objects.nilObject) {
        throw std::runtime_error("Expected the bootstrapped nil object by identity");
    }
    if (stream.peek() != expectedNext) {
        throw std::runtime_error("The input method stopped at the wrong stream position");
    }
}

void loadsSecondByteFromSmalltalkSource() {
    constexpr std::array bytecodes{
        pushFirstArgument, sendUnary, popTop,
        pushFirstArgument, sendUnary, returnTop,
    };
    expectInputMethodByte(readSmalltalkSource(ST80_SECOND_BYTE_SOURCE_PATH), "42", 50, bytecodes);
}

void compilesThreeInputStatements() {
    constexpr std::array bytecodes{
        pushFirstArgument, sendUnary, popTop,
        pushFirstArgument, sendUnary, popTop,
        pushFirstArgument, sendUnary, returnTop,
    };
    constexpr std::string_view source =
        "thirdByteFrom: stream\n    stream nextByte.\n    stream nextByte.\n    ^stream nextByte.";
    expectInputMethodByte(source, "123", 51, bytecodes);
}

void loadsReadByteFromSmalltalkSource() {
    constexpr std::array bytecodes{
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69}, std::byte{0x11}, std::byte{0x7C},
    };
    expectInputMethodByte(readSmalltalkSource(ST80_READ_BYTE_SOURCE_PATH), "xy", 120, bytecodes, 'y');
}

void loadsReadLineFromSmalltalkSource() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto selector = st80::loadBootstrapMethod(
        heap, objects, objects.byteWriteBufferClass, readSmalltalkSource(ST80_READ_LINE_SOURCE_PATH));
    const auto method = heap.lookupMethod(objects.byteWriteBufferClass, selector);
    constexpr std::array bytecodes{
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69}, // Read the first byte.
        std::byte{0x11}, std::byte{0x21}, std::byte{0xE2}, // Check for EOF before the line starts.
        std::byte{0x99}, std::byte{0x11}, std::byte{0x7C}, // Return the original nil at immediate EOF.
        std::byte{0x11}, std::byte{0x24}, std::byte{0xE3}, // Test for a line feed.
        std::byte{0x9A}, std::byte{0x70}, std::byte{0xD5}, std::byte{0x7C}, // Return self contents at a line feed.
        std::byte{0x70}, std::byte{0x11}, std::byte{0xE6}, std::byte{0x87}, // Append the byte and discard the result.
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69}, // Read the next byte.
        std::byte{0x11}, std::byte{0x21}, std::byte{0xE2}, // Check for EOF after at least one byte.
        std::byte{0x9A}, std::byte{0x70}, std::byte{0xD5}, std::byte{0x7C}, // Return the unterminated line.
        std::byte{0xA3}, std::byte{0xE9}, // Jump back to check for a line feed.
    };
    if (!method || !std::ranges::equal(heap.bytecodes(*method), bytecodes)) {
        throw std::runtime_error("Expected the Blue Book bytecodes for readLineFrom: on the write buffer class");
    }

    using Traits = std::istringstream::traits_type;
    struct ReadLineCase {
        const char* source;
        std::optional<std::string_view> expectedLine;
        Traits::int_type expectedNext;
    };
    constexpr std::array cases{
        ReadLineCase{"", std::nullopt, Traits::eof()},
        ReadLineCase{"\nrest", "", Traits::to_int_type('r')},
        ReadLineCase{"xy", "xy", Traits::eof()},
        ReadLineCase{"x", "x", Traits::eof()},
        ReadLineCase{"x\nrest", "x", Traits::to_int_type('r')},
        ReadLineCase{"xy\nrest", "xy", Traits::to_int_type('r')},
    };
    for (const auto& [source, expectedLine, expectedNext] : cases) {
        const auto buffer = heap.newByteWriteBuffer(objects.byteWriteBufferClass, objects.stringClass);
        const auto caller = heap.newCompiledMethod(
            {}, std::array{buffer, objects.standardInput, selector}, sendOneAndReturn);
        std::istringstream stream{source};
        const st80::TerminalInput input{stream, objects.smallIntegerClass, objects.nilObject};
        const auto result = st80::executeMethod(heap, caller, input);

        if (expectedLine) {
            if (heap.classOf(result) != objects.stringClass || heap.stringValue(result) != *expectedLine) {
                throw std::runtime_error("Expected readLineFrom: to return the line as a Smalltalk String");
            }
        } else if (result != objects.nilObject) {
            throw std::runtime_error("Expected readLineFrom: to return the bootstrapped nil at immediate EOF");
        }
        if (stream.peek() != expectedNext) {
            throw std::runtime_error("readLineFrom: stopped at the wrong stream position");
        }
    }
}

void loadsWriteStringFromSmalltalkSource() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto klass = heap.classOf(objects.standardOutput);
    const auto selector = objects.writeStringSelector;
    const auto method = heap.lookupMethod(klass, selector);
    constexpr std::array bytecodes{
        std::byte{0x21}, std::byte{0x69}, // Initialize index to zero.
        std::byte{0x10}, std::byte{0xD2}, std::byte{0x6A}, // Store the string size.
        std::byte{0x11}, std::byte{0x12}, std::byte{0xE3}, // Compare index with count.
        std::byte{0x99}, std::byte{0x10}, std::byte{0x7C}, // Return the original string when done.
        std::byte{0x11}, std::byte{0x25}, std::byte{0xE4}, std::byte{0x69}, // Increment index.
        std::byte{0x10}, std::byte{0x11}, std::byte{0xE6}, std::byte{0x6B}, // Read the byte at index.
        std::byte{0x70}, std::byte{0x13}, std::byte{0xE7}, std::byte{0x87}, // Write and discard the result.
        std::byte{0xA3}, std::byte{0xEC}, // Jump back to compare index with count.
    };
    if (!method || !std::ranges::equal(heap.bytecodes(*method), bytecodes)) {
        throw std::runtime_error("Expected the Blue Book bytecodes for writeString: on the terminal output class");
    }

    constexpr std::array cases{std::string_view{"3\n"}, std::string_view{}, std::string_view{"\0\xff", 2}};
    for (const auto text : cases) {
        const auto string = heap.newString(objects.stringClass, text);
        const auto caller = heap.newCompiledMethod(
            {}, std::array{objects.standardOutput, string, selector}, sendOneAndReturn);
        std::ostringstream output;
        if (st80::executeMethod(heap, caller, output) != string || output.str() != text) {
            throw std::runtime_error("writeString: must write the exact string bytes and return the input string");
        }
    }
}

void loadsPrintDigitOnFromSmalltalkSource() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto selector = objects.printDigitOnSelector;
    const auto method = heap.lookupMethod(objects.smallIntegerClass, selector);
    constexpr std::array bytecodes{
        std::byte{0x70}, std::byte{0x22}, std::byte{0xE1}, std::byte{0x69}, // Compute and store the digit byte.
        std::byte{0x10}, std::byte{0x11}, std::byte{0xE3}, std::byte{0x7C}, // Send nextPutByte: to the argument.
    };
    if (!method || !std::ranges::equal(heap.bytecodes(*method), bytecodes)) {
        throw std::runtime_error("Expected the Blue Book bytecodes for printDigitOn: on SmallInteger");
    }

    constexpr std::array cases{
        std::pair{"1 + 2", "3"},
        std::pair{"0", "0"},
        std::pair{"9", "9"},
    };
    for (const auto& [source, expected] : cases) {
        const auto expression = st80::compileBootstrapExpression(heap, objects, source);
        const auto number = st80::executeMethod(heap, expression);
        const auto buffer = heap.newByteWriteBuffer(objects.byteWriteBufferClass, objects.stringClass);
        const auto print = heap.newCompiledMethod({}, std::array{number, buffer, selector}, sendOneAndReturn);
        static_cast<void>(st80::executeMethod(heap, print));

        const auto contents = heap.newCompiledMethod(
            {}, std::array{buffer, objects.contentsSelector}, sendUnaryAndReturn);
        const auto result = st80::executeMethod(heap, contents);
        if (heap.classOf(result) != objects.stringClass || heap.stringValue(result) != expected) {
            throw std::runtime_error("printDigitOn: must write the decimal digit for " + std::string{source});
        }
    }
}

void loadsPrintStringFromSmalltalkSource() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto selector = objects.printStringSelector;
    const auto method = heap.lookupMethod(objects.smallIntegerClass, selector);
    constexpr std::array bytecodes{
        std::byte{0x41}, std::byte{0xD2}, std::byte{0x68}, // Read the global ByteWriteBuffer and create a buffer.
        std::byte{0x70}, std::byte{0x10}, std::byte{0xE3}, std::byte{0x87}, // Send self printOn: buffer.
        std::byte{0x10}, std::byte{0xD4}, std::byte{0x7C}, // Return buffer contents.
    };
    if (!method || heap.temporaryCount(*method) != 1 || !std::ranges::equal(heap.bytecodes(*method), bytecodes)) {
        throw std::runtime_error("Expected the Blue Book bytecodes for unary SmallInteger printString");
    }
    const auto literals = heap.literals(*method);
    if (literals.size() < 2 || heap.findGlobalAssociation("ByteWriteBuffer") != literals[1]) {
        throw std::runtime_error("The ByteWriteBuffer literal variable must reference its global binding");
    }

    constexpr std::array cases{
        std::pair{"1 + 2", "3"},
        std::pair{"0", "0"},
        std::pair{"9", "9"},
        std::pair{"10", "10"},
        std::pair{"42+1", "43"},
        std::pair{"1002", "1002"},
        std::pair{"9223372036854775807", "9223372036854775807"},
        std::pair{"-9", "-9"},
        std::pair{"-10", "-10"},
        std::pair{"-1002", "-1002"},
        std::pair{"-9223372036854775808", "-9223372036854775808"},
    };
    for (const auto& [source, expected] : cases) {
        const auto expression = st80::compileBootstrapExpression(heap, objects, source);
        const auto number = st80::executeMethod(heap, expression);
        const auto caller = heap.newCompiledMethod({}, std::array{number, selector}, sendUnaryAndReturn);
        const auto first = st80::executeMethod(heap, caller);
        const auto second = st80::executeMethod(heap, caller);
        for (const auto result : {first, second}) {
            if (heap.classOf(result) != objects.stringClass || heap.stringValue(result) != expected) {
                throw std::runtime_error("printString must return the decimal String for " + std::string{source});
            }
        }
        if (first == second) {
            throw std::runtime_error("Each printString send must produce its own String");
        }
    }
}

void loadReplMethods(Heap& heap, const st80::BootstrapObjects& objects) {
    static_cast<void>(st80::loadBootstrapMethod(
        heap, objects, objects.byteWriteBufferClass, readSmalltalkSource(ST80_READ_LINE_SOURCE_PATH)));
    static_cast<void>(st80::loadBootstrapMethod(
        heap, objects, heap.classOf(objects.invalidExpression),
        readSmalltalkSource(ST80_INVALID_EXPRESSION_PRINT_SOURCE_PATH)));
}

void runsOneReplTurn() {
    using st80::test::literalAt;
    using st80::test::sendOneAt;

    Heap heap;
    const auto objects = st80::bootstrap(heap);
    loadReplMethods(heap, objects);

    std::istringstream stream{"1 + 2\n"};
    const st80::TerminalInput input{stream, objects.smallIntegerClass, objects.nilObject};
    std::ostringstream output;

    const auto buffer = heap.newByteWriteBuffer(objects.byteWriteBufferClass, objects.stringClass);
    const auto read = heap.newCompiledMethod(
        {}, std::array{buffer, objects.standardInput, objects.readLineFromSelector}, sendOneAndReturn);
    const auto line = st80::executeMethod(heap, read, input, output);

    const auto expression = st80::compileBootstrapExpression(heap, objects, heap.stringValue(line));
    const auto value = st80::executeMethod(heap, expression, input, output);
    const auto format = heap.newCompiledMethod({}, std::array{value, objects.printStringSelector}, sendUnaryAndReturn);
    const auto text = st80::executeMethod(heap, format, input, output);

    constexpr std::array writeAndTerminate{
        literalAt(0), literalAt(1), sendOneAt(2), popTop,
        literalAt(0), literalAt(3), sendOneAt(4), returnTop,
    };
    const auto lineFeed = heap.newSmallInteger(objects.smallIntegerClass, 10);
    const auto write = heap.newCompiledMethod(
        {}, std::array{objects.standardOutput, text, objects.writeStringSelector, lineFeed, objects.nextPutByteSelector},
        writeAndTerminate);
    static_cast<void>(st80::executeMethod(heap, write, input, output));

    if (output.str() != "3\n") {
        throw std::runtime_error("Expected a REPL turn for 1 + 2 to write exactly 3 followed by a line feed");
    }
}

st80::Oop loadReplEntryPoint(Heap& heap, const st80::BootstrapObjects& objects) {
    loadReplMethods(heap, objects);
    static_cast<void>(st80::loadBootstrapMethod(
        heap, objects, heap.classOf(objects.standardOutput), readSmalltalkSource(ST80_PRINT_RESULT_SOURCE_PATH)));
    const auto runFrom = st80::loadBootstrapMethod(
        heap, objects, heap.classOf(objects.standardOutput), readSmalltalkSource(ST80_RUN_SOURCE_PATH));
    return heap.newCompiledMethod(
        {}, std::array{objects.standardOutput, objects.standardInput, runFrom}, sendOneAndReturn);
}

void expectReplTranscript(Heap& heap, const st80::BootstrapObjects& objects, st80::Oop caller,
                         std::string_view source, std::string_view expected) {
    std::istringstream stream{std::string{source}};
    std::ostringstream output;
    const st80::TerminalInput input{stream, objects.smallIntegerClass, objects.nilObject};
    if (st80::executeMethod(heap, caller, input, output) != objects.nilObject || !stream.eof()) {
        throw std::runtime_error("Smalltalk runFrom: must return the bootstrap nil at EOF");
    }
    if (output.str() != expected) {
        throw std::runtime_error("Unexpected REPL transcript for " + std::string{source} + "\n" + output.str());
    }
}

void runsSmalltalkReplUntilEof() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto caller = loadReplEntryPoint(heap, objects);

    constexpr std::array cases{
        std::pair{"1 + 2\n2 + 3", "st80v0.1> 3\nst80v0.1> 5\nst80v0.1> "},
        std::pair{"42+1\n", "st80v0.1> 43\nst80v0.1> "},
        std::pair{"42 isKindOf: Magnitude\n42 isMemberOf: Integer\nInteger inheritsFrom: Object\n"
                  "Object inheritsFrom: Object\nnil isNil\n42 notNil\n",
                  "st80v0.1> true\nst80v0.1> false\nst80v0.1> true\n"
                  "st80v0.1> false\nst80v0.1> true\nst80v0.1> true\nst80v0.1> "},
        std::pair{"2 <= 3\n2 >= 3\n2 ~= 3\n2 == 2\n2 = nil\n-7 quo: 3\n"
                  "false | true & false\ntrue & true\ntrue | false\nfalse & true\n",
                  "st80v0.1> true\nst80v0.1> false\nst80v0.1> true\nst80v0.1> true\n"
                  "st80v0.1> false\nst80v0.1> -2\nst80v0.1> false\nst80v0.1> true\n"
                  "st80v0.1> true\nst80v0.1> false\nst80v0.1> "},
        std::pair{"('ABC' at: 2) == $B\n$B asciiValue\n$ \n'can''t'\n#yourself == #'yourself'\n"
                  "#'can''t'\nClass name class\nClass class name class\n",
                  "st80v0.1> true\nst80v0.1> 66\nst80v0.1> $ \nst80v0.1> 'can''t'\n"
                  "st80v0.1> true\nst80v0.1> can't\nst80v0.1> Symbol\nst80v0.1> String\nst80v0.1> "},
        std::pair{"Class class\nClass superclass\nObject superclass\nObject class superclass\n7 class\n"
                  "SmallInteger superclass\nSmallInteger class superclass\nSmallInteger class class\n"
                  "true class superclass\nfalse not\n",
                  "st80v0.1> Class class\nst80v0.1> ClassDescription\nst80v0.1> nil\nst80v0.1> Class\n"
                  "st80v0.1> SmallInteger\nst80v0.1> Integer\nst80v0.1> Integer class\nst80v0.1> Metaclass\n"
                  "st80v0.1> Boolean\nst80v0.1> true\nst80v0.1> "},
        std::pair{"2 + 3 * 4\n2 + (3 * 4)\n3 < 5\n5 < 3\nnil\n3 > 5 ifTrue: [ 42 ]\n",
                  "st80v0.1> 20\nst80v0.1> 14\nst80v0.1> true\nst80v0.1> false\nst80v0.1> nil\n"
                  "st80v0.1> nil\nst80v0.1> "},
        std::pair{"42-1\n-42--1\n1-1", "st80v0.1> 41\nst80v0.1> -41\nst80v0.1> 0\nst80v0.1> "},
        std::pair{"1 +\n42+1\n", "st80v0.1> Error: Invalid expression\nst80v0.1> 43\nst80v0.1> "},
        std::pair{"42 unbekannt: 1\n42+1",
                  "st80v0.1> Error: Message not understood: unbekannt:\nst80v0.1> 43\nst80v0.1> "},
        std::pair{"42 error: 'Grüße aus Smalltalk'\n42+1",
                  "st80v0.1> Error: Grüße aus Smalltalk\nst80v0.1> 43\nst80v0.1> "},
        std::pair{"SmallInteger compile: 'doppelt ^self + self'\n"
                  "21 doppelt\n"
                  "SmallInteger compile: 'doppelt ^(self + self'\n"
                  "21 doppelt",
                  "st80v0.1> doppelt\nst80v0.1> 42\n"
                  "st80v0.1> Error: Invalid method: Expected a closing parenthesis\n"
                  "st80v0.1> 42\nst80v0.1> "},
        std::pair{"Smalltalk class == SystemDictionary\n"
                  "(Smalltalk at: #Smalltalk) == Smalltalk\n"
                  "Object subclass: #Counter instanceVariableNames: 'value'\n"
                  "(Smalltalk at: #Counter) == Counter\n"
                  "Counter compile: 'value: aNumber value := aNumber'\n"
                  "Counter compile: 'increment value := value + 1. ^value'\n"
                  "Counter new value: 41; increment",
                  "st80v0.1> true\nst80v0.1> true\nst80v0.1> Counter\nst80v0.1> true\n"
                  "st80v0.1> value:\nst80v0.1> increment\nst80v0.1> 42\nst80v0.1> "},
        std::pair{"Smalltalk at: #CompileTestGlobal put: 41\n"
                  "SmallInteger compile: 'compileTestGlobal ^CompileTestGlobal'\n"
                  "1 compileTestGlobal\n"
                  "Smalltalk at: #CompileTestGlobal put: 42. CompileTestGlobal\n"
                  "1 compileTestGlobal",
                  "st80v0.1> 41\nst80v0.1> compileTestGlobal\nst80v0.1> 41\n"
                  "st80v0.1> 42\nst80v0.1> 42\nst80v0.1> "},
        std::pair{"| x | x := 3. x * 14.\n| x | x := 1. (x + .\n"
                  "| x | x := #(16r2A). x first\nx\n4. 7",
                  "st80v0.1> 42\nst80v0.1> Error: Invalid expression\n"
                  "st80v0.1> 42\nst80v0.1> Error: Invalid expression\nst80v0.1> 7\nst80v0.1> "},
        std::pair{"\n\n42+1\n", "st80v0.1> st80v0.1> st80v0.1> 43\nst80v0.1> "},
        std::pair{"", "st80v0.1> "},
    };
    for (const auto& [source, expected] : cases) {
        expectReplTranscript(heap, objects, caller, source, expected);
    }
}

void collectsDuringReplWithoutLosingState() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto caller = loadReplEntryPoint(heap, objects);
    const auto before = heap.collectionCount();
    heap.setCollectionThreshold(1);

    expectReplTranscript(heap, objects, caller,
        "Object subclass: #Counter instanceVariableNames: 'value'\n"
        "Counter compile: 'value: aNumber value := aNumber'\n"
        "Counter compile: 'increment value := value + 1. ^value'\n"
        "Smalltalk at: #GcCounter put: (Counter new value: 41; yourself). nil\n"
        "(Smalltalk at: #Counter) == Counter\n"
        "GcCounter increment\n"
        "Counter compile: 'reader | saved | saved := value + 100. ^[ saved + 1 ]'\n"
        "Smalltalk at: #GcReadCounter put: GcCounter reader. nil\n"
        "1 +\n"
        "42 unknownDuringCollection: 1\n"
        "GcReadCounter value\n"
        // The old method must keep running with its own literals after it replaces itself.
        "Counter compile: 'replaceAndRead self class compile: ''replaceAndRead ^100''. ^value + 17'\n"
        "GcCounter replaceAndRead\n"
        "GcCounter replaceAndRead",
        "st80v0.1> Counter\nst80v0.1> value:\nst80v0.1> increment\nst80v0.1> nil\nst80v0.1> true\nst80v0.1> 42\n"
        "st80v0.1> reader\nst80v0.1> nil\nst80v0.1> Error: Invalid expression\n"
        "st80v0.1> Error: Message not understood: unknownDuringCollection:\nst80v0.1> 143\n"
        "st80v0.1> replaceAndRead\nst80v0.1> 59\nst80v0.1> 100\nst80v0.1> ");

    if (heap.collectionCount() - before < 2) {
        throw std::runtime_error("Expected repeated garbage collection during one REPL session");
    }
}

void distinguishesUnaryAndKeywordPrintDigitSelectors() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto selector = st80::loadBootstrapMethod(heap, objects, objects.smallIntegerClass, "printDigitOn ^0");
    if (selector == objects.printDigitOnSelector) {
        throw std::runtime_error("A unary printDigitOn selector must differ from printDigitOn:");
    }
}

void compilesExtendedGlobalReferences() {
    Heap heap;
    if (heap.findGlobalAssociation("Smalltalk")) {
        throw std::runtime_error("Global bindings must become available during bootstrap");
    }
    const auto objects = st80::bootstrap(heap);
    std::string source;
    for (unsigned index = 0; index < 32; ++index) {
        source += "1. ";
    }
    source += "Object";

    const auto method = st80::compileBootstrapExpression(heap, objects, source);
    const auto code = heap.bytecodes(method);
    const auto literals = heap.literals(method);
    constexpr std::array lastInstruction{std::byte{0x80}, std::byte{0xE0}, std::byte{0x7C}};
    if (code.size() < lastInstruction.size() ||
        !std::ranges::equal(code.last(lastInstruction.size()), lastInstruction) ||
        literals.size() != 33 || heap.findGlobalAssociation("Object") != literals[32]) {
        throw std::runtime_error("An extended global push must use the canonical Association at literal index 32");
    }
    expectResult(heap, method, objects.objectClass, "An extended global push must read the Association's value");
}

void resolvesLocalsBeforeBootstrapClassNames() {
    constexpr std::string_view source =
        "readByteFrom: input | ByteWriteBuffer | ByteWriteBuffer := input nextByte. ^ByteWriteBuffer";
    constexpr std::array bytecodes{
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69}, std::byte{0x11}, std::byte{0x7C},
    };
    expectInputMethodByte(source, "xy", 120, bytecodes, 'y');
}

constexpr std::string_view loopMethodStart = "skipXsFrom: input | byte | byte := input nextByte. ";
constexpr std::array readIntoByte{pushFirstArgument, sendUnary, std::byte{0x69}};
constexpr std::array returnByte{std::byte{0x11}, returnTop};

void compilesIfTrueNilGuardInLoadedMethod() {
    constexpr std::string_view source = R"(
        secondByteOrNilFrom: input
            | byte |
            byte := input nextByte.
            (byte == nil) ifTrue: [ ^byte ].
            ^input nextByte
    )";
    constexpr std::array bytecodes{
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69},
        std::byte{0x11}, std::byte{0x21}, std::byte{0xE2}, // Send == nil.
        std::byte{0x99}, std::byte{0x11}, std::byte{0x7C}, // Skip the early return if false.
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x7C},
    };
    expectInputMethodByte(source, "", std::nullopt, bytecodes);
    expectInputMethodByte(source, "xyz", 121, bytecodes, 'z');
}

void compilesIfTrueNilGuardInsideWhileTrue() {
    const auto source = std::string{loopMethodStart} +
        "[ byte = 120 ] whileTrue: [ byte := input nextByte. (byte == nil) ifTrue: [ ^byte. ] ]. ^byte";
    constexpr std::array bytecodes{
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69},
        std::byte{0x11}, std::byte{0x22}, std::byte{0xE1},
        std::byte{0xAC}, std::byte{0x0B},
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69},
        std::byte{0x11}, std::byte{0x23}, std::byte{0xE4},
        std::byte{0x99}, std::byte{0x11}, std::byte{0x7C},
        std::byte{0xA3}, std::byte{0xF0},
        std::byte{0x11}, std::byte{0x7C},
    };
    // At EOF the guard returns before the loop can send = to nil.
    expectInputMethodByte(source, "x", std::nullopt, bytecodes);
    expectInputMethodByte(source, "xxyrest", 121, bytecodes, 'r');
}

void compilesIfTrueNilGuardWithExtendedSends() {
    constexpr std::array extendedGuard{
        std::byte{0x11}, std::byte{0x2F}, std::byte{0x83}, std::byte{0x30},
        std::byte{0x99}, std::byte{0x11}, std::byte{0x7C},
    };
    constexpr std::array doubleExtendedGuard{
        std::byte{0x11}, std::byte{0x80}, std::byte{0xA0}, std::byte{0x84}, std::byte{1}, std::byte{33},
        std::byte{0x99}, std::byte{0x11}, std::byte{0x7C},
    };
    const std::array cases{
        std::pair{13u, std::span<const std::byte>{extendedGuard}},
        std::pair{30u, std::span<const std::byte>{doubleExtendedGuard}},
    };
    for (const auto& [loopCount, guard] : cases) {
        auto source = std::string{loopMethodStart};
        std::vector<std::byte> bytecodes{readIntoByte.begin(), readIntoByte.end()};
        for (unsigned slot = 2; slot < loopCount + 2; ++slot) {
            source += "[ byte = 120 ] whileTrue: []. ";
            bytecodes.insert(bytecodes.end(), {
                std::byte{0x11}, static_cast<std::byte>(0x20 + slot), std::byte{0xE1},
                std::byte{0xAC}, std::byte{0x02}, std::byte{0xA3}, std::byte{0xF9},
            });
        }
        bytecodes.insert(bytecodes.end(), guard.begin(), guard.end());
        bytecodes.insert(bytecodes.end(), returnByte.begin(), returnByte.end());
        expectInputMethodByte(source + "(byte == nil) ifTrue: [ ^byte ]. ^byte", "yrest", 121, bytecodes, 'r');
    }
}

void loadsSkipXsFromSmalltalkSource() {
    const auto source = readSmalltalkSource(ST80_SKIP_XS_SOURCE_PATH);
    constexpr std::array bytecodes{
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69}, // Read the first byte.
        std::byte{0x11}, std::byte{0x22}, std::byte{0xE1}, // Send = to the current byte.
        std::byte{0xAC}, std::byte{0x05}, // Exit past the body and backward jump if false.
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69}, // Read and store the next byte.
        std::byte{0xA3}, std::byte{0xF6}, // Jump back ten bytes to recheck the condition.
        std::byte{0x11}, std::byte{0x7C}, // Return the first non-x byte.
    };
    expectInputMethodByte(source, "xxyrest", 121, bytecodes, 'r');
    expectInputMethodByte(source, "yrest", 121, bytecodes, 'r');
}

void compilesWhileTrueWithMultipleBodyStatements() {
    const auto source = std::string{loopMethodStart} +
        "[ byte = 120 ] whileTrue: [ input nextByte. byte := input nextByte. ]. ^byte";
    constexpr std::array bytecodes{
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69},
        std::byte{0x11}, std::byte{0x22}, std::byte{0xE1},
        std::byte{0xAC}, std::byte{0x08},
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x87},
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x69},
        std::byte{0xA3}, std::byte{0xF3},
        std::byte{0x11}, std::byte{0x7C},
    };
    expectInputMethodByte(source, "x?yrest", 121, bytecodes, 'r');
}

void expectInputMethodRejection(std::string_view source, std::string_view expected) {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    try {
        static_cast<void>(st80::loadBootstrapMethod(heap, objects, source));
    } catch (const std::runtime_error& error) {
        if (std::string_view{error.what()} == expected) {
            return;
        }
        throw std::runtime_error("Wrong error for " + std::string{source} + "\nExpected " +
                                 std::string{expected} + "\nGot " + error.what());
    }
    throw std::runtime_error("Expected the bootstrap compiler to reject the method");
}

void rejectsMalformedIfTrueNilGuard() {
    constexpr auto invalidGuard = "Expected (condition) ifTrue: [^expression]";
    constexpr auto invalidMethod = "Invalid bootstrap method";
    constexpr std::array cases{
        std::pair{"( == nil) ifTrue: [ ^byte ]. ^byte", "Expected a decimal SmallInteger literal"},
        std::pair{"(byte ==) ifTrue: [ ^byte ]. ^byte", "Expected a decimal SmallInteger literal"},
        std::pair{"(byte == nil. ifTrue: [ ^byte ]. ^byte", "Expected a closing parenthesis"},
        std::pair{"(byte == nil) ifTrue: ^byte", "Expected a decimal SmallInteger literal"},
        std::pair{"(byte == nil) ifTrue: [ ^byte. ^byte", invalidGuard},
        std::pair{"(unknown == nil) ifTrue: [ ^byte ]. ^byte", invalidMethod},
        std::pair{"(byte == nil) ifTrue: [ ^unknown ]. ^byte", invalidMethod},
    };
    for (const auto& [guard, expected] : cases) {
        expectInputMethodRejection(std::string{loopMethodStart} + guard, expected);
    }
}

void rejectsMalformedWhileTrueSource() {
    constexpr auto invalidBody = "Expected a period or closing bracket in whileTrue: body";
    constexpr auto invalidMethod = "Invalid bootstrap method";
    constexpr std::array cases{
        std::pair{"[ = 120 ] whileTrue: []. ^byte", "Expected a decimal SmallInteger literal"},
        std::pair{"[ byte = 120", "Expected a period or closing bracket in block body"},
        std::pair{"[ unknown = 120 ] whileTrue: []. ^byte", invalidMethod},
        std::pair{"[ byte = nope ] whileTrue: []. ^byte", invalidMethod},
        std::pair{"[ byte = 9223372036854775808 ] whileTrue: []. ^byte", "SmallInteger literal out of range"},
        std::pair{"[ byte = 120 ] whileTrue: [ input nextByte 42 ]. ^byte", invalidBody},
        std::pair{"[ byte = 120 ] whileTrue: [ input nextByte", invalidBody},
        std::pair{"[ byte = 120 ] whileTrue: [ input nextByte.", invalidBody},
        std::pair{"[ byte = 120 ] whileTrue: [] ^byte", invalidMethod},
    };
    for (const auto& [loop, expected] : cases) {
        expectInputMethodRejection(std::string{loopMethodStart} + loop, expected);
    }
}

void enforcesWhileTrueJumpRange() {
    constexpr std::array conditionAndExit{
        std::byte{0x11}, std::byte{0x22}, std::byte{0xE1}, std::byte{0xAF}, std::byte{0xFB},
    };
    constexpr std::array discardByte{pushFirstArgument, sendUnary, popTop};
    constexpr std::array longestBackJump{std::byte{0xA0}, std::byte{0x00}};
    constexpr std::string_view bodyStatement = "input nextByte. ";
    auto source = std::string{loopMethodStart} + "[ byte = 120 ] whileTrue: [ ";
    std::vector<std::byte> bytecodes{readIntoByte.begin(), readIntoByte.end()};
    bytecodes.insert(bytecodes.end(), conditionAndExit.begin(), conditionAndExit.end());

    // The test, exit, and backward jump take seven bytes, leaving 1017 for the body.
    for (int statement = 0; statement < 339; ++statement) {
        source += bodyStatement;
        bytecodes.insert(bytecodes.end(), discardByte.begin(), discardByte.end());
    }
    bytecodes.insert(bytecodes.end(), longestBackJump.begin(), longestBackJump.end());
    bytecodes.insert(bytecodes.end(), returnByte.begin(), returnByte.end());
    expectInputMethodByte(source + "]. ^byte", "yrest", 121, bytecodes, 'r');
    source += bodyStatement;
    expectInputMethodRejection(source + "]. ^byte", "whileTrue: loop exceeds the Blue Book jump range");
}

void compilesWhileTrueWithExtendedLiterals() {
    auto source = std::string{loopMethodStart};
    std::vector<std::byte> bytecodes{readIntoByte.begin(), readIntoByte.end()};
    for (unsigned slot = 2; slot < 64; ++slot) {
        source += "[ byte = " + std::to_string(1000 + slot) + " ] whileTrue: []. ";
        bytecodes.push_back(std::byte{0x11});
        if (slot < 32) {
            bytecodes.push_back(static_cast<std::byte>(0x20 + slot));
        } else {
            bytecodes.insert(bytecodes.end(), {std::byte{0x80}, static_cast<std::byte>(0x80 + slot)});
        }
        // The extra byte of the extended literal push also lengthens the backward jump.
        bytecodes.insert(bytecodes.end(), {
            std::byte{0xE1}, std::byte{0xAC}, std::byte{0x02}, std::byte{0xA3},
            slot < 32 ? std::byte{0xF9} : std::byte{0xF8},
        });
    }
    bytecodes.insert(bytecodes.end(), returnByte.begin(), returnByte.end());
    expectInputMethodByte(source + "^byte", "yrest", 121, bytecodes, 'r');
    expectInputMethodRejection(source + "[ byte = 1064 ] whileTrue: []. ^byte",
                               "Too many literals in bootstrap method");
}

void compilesExtendedTemporaryAccess() {
    constexpr std::array bytecodes{
        std::byte{0x10}, std::byte{0xD0}, std::byte{0x82}, std::byte{0x50},
        std::byte{0x80}, std::byte{0x50}, std::byte{0x7C},
    };
    constexpr std::string_view source =
        "readByteFrom: input | a b c d e f g h i j k l m n o byte | byte := input nextByte. ^byte";
    expectInputMethodByte(source, "xy", 120, bytecodes, 'y');
}

void rejectsInvalidBootstrapMethodSource() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::string_view expectedError = "Invalid bootstrap method";
    constexpr std::array invalidMethods{
        "2byteFrom: input\n    ^input nextByte",
        "secondByteFrom input\n    ^input nextByte",
        "secondByteFrom : input\n    ^input nextByte",
        "secondByteFrom:",
        "secondByteFrom: self\n    ^self nextByte",
        "secondByteFrom: input\n    ^other nextByte",
        "readLineFrom: input\n    ^self nextPutByte:",
        "readLineFrom: input\n    ^self nextPutByte: missingTemporary",
        "writeString: text\n    ^text byteAt: missingIndex",
        "printDigitOn: stream\n    ^stream nextPutByte: missingByte",
        "printString\n    ^UnknownKernelClass contents",
        "run\n    ^self writeString: missingText",
        "secondByteFrom: input\n    input nextByte\n    ^input nextByte",
        "secondByteFrom: input\n    ^input nextByte. input nextByte",
        "readByteFrom: input | byte | other := input nextByte. ^byte",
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

void rejectsInvalidTemporaryDeclarations() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr auto invalidDeclaration = "Invalid temporary declaration in bootstrap method";
    constexpr std::array invalidMethods{
        std::pair{"readByteFrom: input | byte", invalidDeclaration},
        std::pair{"readByteFrom: input | nil | ^input nextByte", invalidDeclaration},
        std::pair{"readByteFrom: input | input | ^input nextByte", invalidDeclaration},
        std::pair{"readByteFrom: input | byte byte | ^input nextByte", invalidDeclaration},
        std::pair{"readByteFrom: input | a b c d e f g h i j k l m n o p q r s t u v w x y z aa bb cc dd ee |"
                  " ^input nextByte", "Too many temporaries in bootstrap method"},
    };
    for (const auto& [source, expected] : invalidMethods) {
        try {
            static_cast<void>(st80::loadBootstrapMethod(heap, objects, source));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == expected) {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected the temporary declaration to be rejected");
    }
}

void loadsBinaryPrimitiveMethodWithFallback() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto [receiver, selector] = st80::loadBootstrapMethod(heap, objects, "+ operand <primitive: 1> ^operand");
    const auto operand = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, operand, selector}, sendOneAndReturn);
    if (selector != objects.additionSelector) {
        throw std::runtime_error("A loaded binary method must share the bootstrap selector");
    }
    expectResult(heap, caller, operand, "The primitive fallback must return the original argument");
}

void rejectsInvalidPrimitiveDeclarations() {
    constexpr auto invalidPrimitive = "Expected a positive primitive number followed by >";
    for (const auto* source : {"method <primitive: 1", "method <primitive: >", "method <primitive: 0>",
                               "method <primitive: 1x>", "method <primitive: 99999999999999999999>"}) {
        expectInputMethodRejection(source, invalidPrimitive);
    }
}

void loadsBinaryMethodsOnTheirDeclaredClass() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto selector = st80::loadQualifiedBootstrapMethod(
        heap, objects, "SmallInteger>>= anInteger <primitive: 7>");
    const auto integerMethod = heap.lookupMethod(objects.smallIntegerClass, selector);
    const auto objectMethod = heap.lookupMethod(objects.objectClass, selector);
    if (selector != objects.equalitySelector || !integerMethod || !objectMethod ||
        heap.primitiveNumber(*integerMethod) != 7 || *integerMethod == *objectMethod) {
        throw std::runtime_error("The class-qualified header must install the SmallInteger override");
    }

    try {
        static_cast<void>(st80::loadBootstrapMethod(heap, objects, objects.objectClass, "SmallInteger>>= other ^self"));
    } catch (const st80::BootstrapSourceError& error) {
        if (std::string_view{error.what()} == "Method header names a different class") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected a conflicting explicit class to be rejected");
}

void rejectsMissingOrUnknownMethodClass() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array cases{
        std::pair{"method ^self", "Expected ClassName>> in method header"},
        std::pair{"Object class method ^self", "Expected ClassName>> in method header"},
        std::pair{"MissingClass>>method ^self", "Unknown class in method header: MissingClass"},
        std::pair{"MissingClass class>>method ^self", "Unknown class in method header: MissingClass class"},
    };
    for (const auto& [source, expected] : cases) {
        try {
            static_cast<void>(st80::loadQualifiedBootstrapMethod(heap, objects, source));
        } catch (const st80::BootstrapSourceError& error) {
            if (std::string_view{error.what()} == expected) {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected the method class declaration to be rejected");
    }
}

void compilesLexicalSuperSends() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{integer, objects.yourselfSelector}, sendUnaryAndReturn);
    const auto superclass = heap.findClass("Integer").value();
    for (const auto fillerCount : {0, 33}) {
        std::string source = "Integer>>yourself | unused | ";
        for (auto index = 0; index < fillerCount; ++index) {
            source += "unused := 42. ";
        }
        source += "^super yourself";
        const auto selector = st80::loadQualifiedBootstrapMethod(heap, objects, source);
        const auto method = heap.lookupMethod(superclass, selector).value();
        const auto opcode = fillerCount == 0 ? st80::Opcode::extendedSuperSend : st80::Opcode::doubleExtendedSuperSend;
        if (std::ranges::find(heap.bytecodes(method), static_cast<std::byte>(opcode)) == heap.bytecodes(method).end() ||
            heap.fields(heap.literals(method).back())[1] != superclass) {
            throw std::runtime_error("Expected a super send and its lexical method class association");
        }
        expectResult(heap, caller, integer, "super must search above Integer while retaining the SmallInteger receiver");
    }
}

void rejectsInvalidSuperAndKeywordSends() {
    constexpr auto missingSuperclass = "A super send requires a method class with a superclass";
    expectInputMethodRejection("test ^super yourself", missingSuperclass);
    expectInputMethodRejection("Object>>test ^super yourself", missingSuperclass);
    expectInputMethodRejection("Integer>>test ^super", "Expected a message after super");
    expectInputMethodRejection("Integer>>test ^1 + super", "Expected a message after super");
    expectInputMethodRejection("Integer>>test ^self isKindOf: super", "Expected a message after super");
    expectInputMethodRejection("Integer>>test ^super yourself; yourself", "A cascade cannot send directly to super");
    expectInputMethodRejection("Object>>test ^self isKindOf:", "Invalid bootstrap method");
}

void limitsMethodArgumentsAndKeywordSends() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    std::string pattern;
    std::string arguments;
    for (unsigned index = 1; index <= 31; ++index) {
        pattern += "part: arg" + std::to_string(index) + ' ';
        arguments += "part: " + std::to_string(index) + ' ';
    }
    st80::loadBootstrapClasses(heap, "Object subclass: #LongKeyword.");
    static_cast<void>(st80::loadQualifiedBootstrapMethod(heap, objects, "LongKeyword>>" + pattern + "^arg31"));
    const auto expression = st80::compileBootstrapExpression(heap, objects, "LongKeyword new " + arguments + ".");
    if (heap.smallIntegerValue(st80::executeMethod(heap, expression)) != 31) {
        throw std::runtime_error("The largest keyword send must pass its final argument");
    }

    expectInputMethodRejection("first: value second: value ^value", "Invalid bootstrap method");
    expectInputMethodRejection(pattern + "part: arg32 ^arg32", "Too many arguments in bootstrap method");
    expectInputMethodRejection("test ^nil " + arguments + "part: 32", "Invalid bootstrap method");
    expectInputMethodRejection("test | a b c d e f g h i j k l m n o p q r s t u v w x y z aa bb cc dd ee | "
        "^[ :overflow | overflow ]", "Invalid block argument in bootstrap method");
    try {
        static_cast<void>(st80::compileBootstrapExpression(heap, objects, "LongKeyword new " + arguments + "part: 32"));
    } catch (const st80::BootstrapSourceError& error) {
        if (std::string_view{error.what()} == "Unexpected text after expression") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected a keyword expression above the argument limit to be rejected");
}

void limitsLoadedMethodDepthAndJumpOffsets() {
    expectInputMethodRejection("test ^" + std::string(128, '(') + "1" + std::string(128, ')'),
                               "Bootstrap expression is nested too deeply");
    std::string oversized = "1";
    for (unsigned index = 0; index < 1023; ++index) {
        oversized += " yourself";
    }
    expectInputMethodRejection("test ^[ " + oversized + " ]", "Block exceeds the Blue Book jump range");
    expectInputMethodRejection("test (false) ifTrue: [ ^" + oversized + " ]. ^nil",
                               "ifTrue: block exceeds the Blue Book jump range");
}

void preservesNonInlinedBlockSends() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    static_cast<void>(st80::defineBootstrapSubclass(heap, objects.objectClass, "BlockSends", ""));
    constexpr std::array methods{
        "BlockSends>>value (false) ifTrue: [ 1 ]. ^42",
        "BlockSends>>value (false) ifTrue: [ ^1 ] yourself. ^42",
        "BlockSends>>value (false) yourself. ^42",
        "BlockSends>>value [:each | each] value: 1. ^42",
        "BlockSends>>value [] value. ^42",
        "BlockSends>>value [ false ] value. ^42",
        "BlockSends>>value [ false ] whileTrue: 1. ^42",
        "BlockSends>>value | running | running := true. "
            "[ true yourself & running ] whileTrue: [ running := false ]. ^42",
    };
    for (const auto* source : methods) {
        static_cast<void>(st80::loadQualifiedBootstrapMethod(heap, objects, source));
        const auto method = st80::compileBootstrapExpression(heap, objects, "BlockSends new value");
        if (heap.smallIntegerValue(st80::executeMethod(heap, method)) != 42) {
            throw std::runtime_error("Invalid control-message result for " + std::string{source});
        }
    }

    const auto argumentBlock = st80::compileBootstrapExpression(heap, objects, "false ifTrue: [ :unused | 42 ]");
    if (st80::executeMethod(heap, argumentBlock) != objects.nilObject) {
        throw std::runtime_error("The compiler must defer argument blocks to ordinary sends");
    }
}

void comparesTwoTemporariesInAnIdentityGuard() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto [receiver, selector] = st80::loadBootstrapMethod(heap, objects,
        "identical | left right | left := self. right := self. (left == right) ifTrue: [ ^true ]. ^false");
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);
    // Install Object's identity primitive on the synthetic test receiver's class.
    const auto identity = heap.lookupMethod(objects.objectClass, objects.identitySelector).value();
    heap.installMethod(heap.classOf(receiver), objects.identitySelector, identity);
    expectResult(heap, caller, objects.trueObject, "A temporary may be the right operand of an identity guard");
}

void loadsClassHierarchyFromSource() {
    Heap heap;
    constexpr std::string_view required[]{"Counter", "CounterBase"};
    st80::loadBootstrapClasses(heap, R"(
        nil subclass: #Root.
        Root subclass: #Class.
        Root subclass: #Metaclass.
        Root subclass: #CounterBase.
        CounterBase subclass: #'Counter'.
    )", required);

    const auto root = heap.findClass("Root").value();
    const auto classClass = heap.findClass("Class").value();
    const auto metaclassClass = heap.findClass("Metaclass").value();
    const auto base = heap.findClass("CounterBase").value();
    const auto counter = heap.findClass("Counter").value();
    const auto meta = heap.findClass("Counter class").value();
    if (heap.superclassOf(root) != st80::Oop{} || heap.superclassOf(classClass) != root ||
        heap.superclassOf(base) != root || heap.superclassOf(counter) != base ||
        heap.superclassOf(meta) != heap.classOf(base) || heap.classOf(counter) != meta ||
        heap.classOf(meta) != metaclassClass || heap.superclassOf(heap.classOf(root)) != classClass) {
        throw std::runtime_error("Expected the hierarchy and class references declared in source");
    }

    constexpr std::string_view extensionRequires[]{"Counter", "ExtendedCounter"};
    st80::loadBootstrapClasses(heap, "Counter subclass: #ExtendedCounter.", extensionRequires);
    const auto extended = heap.findClass("ExtendedCounter").value();
    if (heap.superclassOf(extended) != counter || heap.superclassOf(heap.classOf(extended)) != meta) {
        throw std::runtime_error("Expected a new subclass of the existing Counter class");
    }

    try {
        st80::loadBootstrapClasses(heap, "Root subclass: #Counter.");
    } catch (const st80::BootstrapSourceError& error) {
        if (std::string_view{error.what()} == "Duplicate class declaration: Counter") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected a registered class name to be rejected on redeclaration");
}

void rejectsInvalidClassHierarchySourceBeforeRegistration() {
    constexpr auto invalidDeclaration = "Expected superclass subclass: #Name. in bootstrap hierarchy";
    constexpr std::array cases{
        std::pair{"123 subclass: #Class.", invalidDeclaration},
        std::pair{"nil invalid: #Class.", invalidDeclaration},
        std::pair{"nil subclass #Class.", invalidDeclaration},
        std::pair{"nil subclass: Class.", invalidDeclaration},
        std::pair{"nil subclass: #Class", invalidDeclaration},
        std::pair{"nil subclass: #'Class", "Unterminated class name symbol"},
        std::pair{"nil subclass: #'Class class'.", invalidDeclaration},
        std::pair{"nil subclass: #Root.", "Bootstrap hierarchy requires Class"},
        std::pair{"nil subclass: #Class. Missing subclass: #Counter.", "Unknown superclass: Missing"},
        std::pair{"nil subclass: #Class. Class subclass: #Class.", "Duplicate class declaration: Class"},
        std::pair{"nil subclass: #Class.", "Bootstrap hierarchy requires Metaclass"},
        std::pair{"nil subclass: #Class. Class subclass: #Metaclass.", "Missing bootstrap class: Counter"},
    };
    Heap heap;
    constexpr std::string_view required[]{"Counter"};
    for (const auto& [source, expected] : cases) {
        try {
            st80::loadBootstrapClasses(heap, source, required);
        } catch (const st80::BootstrapSourceError& error) {
            if (std::string_view{error.what()} != expected) {
                throw;
            }
            if (heap.findClass("Class") || heap.findClass("Root")) {
                throw std::runtime_error("Invalid source must leave the class registry untouched");
            }
            continue;
        }
        throw std::runtime_error("Expected the invalid hierarchy to be rejected");
    }

    static_cast<void>(heap.newClass("Class class", {}));
    try {
        st80::loadBootstrapClasses(heap, "nil subclass: #Class. Class subclass: #Metaclass.");
    } catch (const st80::BootstrapSourceError& error) {
        if (std::string_view{error.what()} == "Duplicate metaclass: Class class" && !heap.findClass("Class")) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected the existing metaclass name to be rejected before registration");
}

void validatesSuperclassBeforeRuntimeClassRegistration() {
    Heap heap;
    const auto root = heap.newClass("Root", {});
    const auto expectRejection = [&](st80::Oop superclass) {
        try {
            static_cast<void>(st80::defineBootstrapSubclass(heap, superclass, "Candidate", ""));
        } catch (const st80::BootstrapSourceError& error) {
            if (std::string_view{error.what()} != "Expected an ordinary superclass" ||
                heap.findClass("Candidate") || heap.findClass("Candidate class")) {
                throw;
            }
            return;
        }
        throw std::runtime_error("An inconsistent superclass must leave the class registry untouched");
    };
    expectRejection(root);
    static_cast<void>(heap.newClass("Class", {}));
    expectRejection(root);
    const auto metaclassClass = heap.newClass("Metaclass", {});
    expectRejection(heap.newInstance(root, 0));
    const auto rootMetaclass = heap.newClass("Root class", {});
    expectRejection(root);
    heap.setClass(root, rootMetaclass);
    expectRejection(root);
    heap.setClass(rootMetaclass, metaclassClass);
    const auto candidate = st80::defineBootstrapSubclass(heap, root, "Candidate", "");
    if (heap.superclassOf(candidate) != root || heap.superclassOf(heap.classOf(candidate)) != rootMetaclass) {
        throw std::runtime_error("A valid superclass must link both the new class and its metaclass");
    }
}

void validatesQualifiedMethodDeclaration() {
    Heap heap;
    try {
        st80::declareQualifiedBootstrapMethod(heap, "test ^self");
    } catch (const st80::BootstrapSourceError& error) {
        if (std::string_view{error.what()} == "Expected ClassName>> in method header" && !heap.findSymbol("test")) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected the declaration to require a qualified method name");
}

void confinesMethodReplacementToTheSelectedClassAndSelector() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto base = st80::defineBootstrapSubclass(heap, objects.objectClass, "EditBase", "");
    const auto child = st80::defineBootstrapSubclass(heap, base, "EditChild", "");
    const auto selector = st80::loadBootstrapMethod(heap, objects, base, "value ^41");
    const auto baseMethod = heap.lookupLocalMethod(base, selector);

    const auto reject = [&](st80::Oop owner, std::string_view source, std::string_view selected, std::string_view error) {
        try {
            static_cast<void>(st80::loadBootstrapMethod(heap, objects, owner, source, selected));
        } catch (const st80::BootstrapSourceError& caught) {
            if (caught.what() == error) {
                return;
            }
            throw;
        }
        throw std::runtime_error("An incompatible method replacement was accepted");
    };
    reject(child, "value ^42", "value", "The selected method is not defined on this side.");
    reject(base, "unknown ^42", "unknown", "The selected method is not defined on this side.");
    reject(base, "renamed ^42", "value", "The selector of the selected method must stay the same.");
    if (!baseMethod || heap.lookupLocalMethod(base, selector) != baseMethod ||
        heap.lookupLocalMethod(child, selector) || heap.findSymbol("renamed")) {
        throw std::runtime_error("Rejected replacements must leave the existing method and selectors intact");
    }

    if (st80::loadBootstrapMethod(heap, objects, base, "EditBase>>value ^42", "value") != selector) {
        throw std::runtime_error("Replacing a method must preserve the identity of its selector");
    }
    const auto method = st80::compileBootstrapExpression(heap, objects, "EditChild new value");
    if (heap.smallIntegerValue(st80::executeMethod(heap, method)) != 42) {
        throw std::runtime_error("A valid replacement must also take effect for inherited sends");
    }
}

void compilesNativeClassReferencesBeforeBootstrappingGlobals() {
    Heap heap;
    const auto klass = heap.newClass("Standalone", {});
    const auto [receiver, selector] = st80::loadBootstrapMethod(heap, {}, "reference ^Standalone");
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);
    expectResult(heap, caller, klass, "A loaded method must find registered classes before Smalltalk globals exist");
}

void limitsInstanceVariableOperands() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    std::string fields;
    for (unsigned index = 0; index <= 64; ++index) {
        fields += "slot" + std::to_string(index) + ' ';
    }
    const auto wideClass = st80::defineBootstrapSubclass(heap, objects.objectClass, "WideOperands", fields);
    static_cast<void>(st80::loadBootstrapMethod(heap, objects, wideClass, "store: value slot63 := value. ^slot63"));
    static_cast<void>(st80::loadBootstrapMethod(heap, objects, wideClass,
        "storeThroughBlock: value ^([ slot63 := value ] value) + slot63"));
    for (const auto* source : {"WideOperands new store: 42", "WideOperands new storeThroughBlock: 21"}) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        if (heap.smallIntegerValue(st80::executeMethod(heap, method)) != 42) {
            throw std::runtime_error("Expected the highest encodable field offset to work");
        }
    }
    for (const auto* source : {"read ^slot64", "store: value slot64 := value. ^value"}) {
        try {
            static_cast<void>(st80::loadBootstrapMethod(heap, objects, wideClass, source));
        } catch (const st80::BootstrapSourceError& error) {
            if (std::string_view{error.what()} == "Instance variable exceeds the Blue Book bytecode range") {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected an unencodable instance variable access to be rejected");
    }
}

void validatesNamedAndInheritedInstanceLayoutsBeforeInstallingClasses() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array invalidDeclarations{
        "Object subclass: #Candidate instanceVariableNames: value.",
        "Object subclass: #Candidate instanceVariableNames: 'nil'.",
        "Object subclass: #Candidate instanceVariableNames: 'slot slot'.",
        "Object subclass: #Candidate instanceVariableNames: 'slot'. Candidate subclass: #Duplicate instanceVariableNames: 'slot'.",
        "Object subclass: #Candidate. String variableWordSubclass: #WrongFormat.",
        "String subclass: #Candidate instanceVariableNames: 'slot'.",
    };
    for (const auto* declaration : invalidDeclarations) {
        try {
            st80::loadBootstrapClasses(heap, declaration);
        } catch (const st80::BootstrapSourceError&) {
            if (heap.findClass("Candidate") || heap.findClass("Candidate class")) {
                throw std::runtime_error("An invalid instance layout must leave the class registry untouched");
            }
            continue;
        }
        throw std::runtime_error("An invalid instance layout was accepted");
    }

    st80::loadBootstrapClasses(heap, "Object subclass: #WideLayout instanceVariableNames: "
        "'a b c d e f g h i j k l m n o p q'.");
    static_cast<void>(st80::loadQualifiedBootstrapMethod(
        heap, objects, "WideLayout>>testField: number q := number. ^q"));
    const auto caller = st80::compileBootstrapExpression(heap, objects, "WideLayout new testField: 42");
    if (heap.smallIntegerValue(st80::executeMethod(heap, caller)) != 42) {
        throw std::runtime_error("Extended field access must address the declared slot");
    }
}

void rejectsMalformedBlocksAndComments() {
    constexpr std::array cases{
        std::pair{"block ^[:self | 1]", "Invalid block argument in bootstrap method"},
        std::pair{"block ^[:a :a | a]", "Invalid block argument in bootstrap method"},
        std::pair{"block ^[:a a]", "Expected | after block arguments"},
        std::pair{"block ^[ 1. 2", "Expected a period or closing bracket in block body"},
        std::pair{"block ^[ ^1. 2 ]", "Expected a period or closing bracket in block body"},
        std::pair{"block [ $", "Expected a character after $"},
        std::pair{"block ^(1 + 2", "Expected a closing parenthesis"},
        std::pair{"block \"unclosed", "Expected the closing quote of a Smalltalk comment"},
    };
    for (const auto& [source, expected] : cases) {
        expectInputMethodRejection(source, expected);
    }
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"compilesSmallIntegerYourself", compilesSmallIntegerYourself},
        TestCase{"validatesNamedAndInheritedInstanceLayoutsBeforeInstallingClasses",
                 validatesNamedAndInheritedInstanceLayoutsBeforeInstallingClasses},
        TestCase{"rejectsMalformedBlocksAndComments", rejectsMalformedBlocksAndComments},
        TestCase{"compilesBootstrapIntegerLiteral", compilesBootstrapIntegerLiteral},
        TestCase{"compilesBootstrapMethodStringLiterals", compilesBootstrapMethodStringLiterals},
        TestCase{"rejectsUnterminatedBootstrapStringLiteral", rejectsUnterminatedBootstrapStringLiteral},
        TestCase{"compilesSmallIntegerAddition", compilesSmallIntegerAddition},
        TestCase{"compilesGroupedAndChainedExpressions", compilesGroupedAndChainedExpressions},
        TestCase{"compilesSendsToUnknownSelectors", compilesSendsToUnknownSelectors},
        TestCase{"sendsCascadeMessagesToTheSameReceiver", sendsCascadeMessagesToTheSameReceiver},
        TestCase{"compilesLiteralArraysWithStableIdentity", compilesLiteralArraysWithStableIdentity},
        TestCase{"compilesRadixIntegerLiterals", compilesRadixIntegerLiterals},
        TestCase{"rejectsMalformedExtendedBootstrapSyntax", rejectsMalformedExtendedBootstrapSyntax},
        TestCase{"returnsTheReceiverAfterAnImplicitMethodReturn", returnsTheReceiverAfterAnImplicitMethodReturn},
        TestCase{"compilesMultipleStatementsAsOneReplInput", compilesMultipleStatementsAsOneReplInput},
        TestCase{"compilesComparisonsAndSingletons", compilesComparisonsAndSingletons},
        TestCase{"compilesIfTrueWithTrueReceiver", compilesIfTrueWithTrueReceiver},
        TestCase{"compilesIfTrueWithFalseReceiver", compilesIfTrueWithFalseReceiver},
        TestCase{"rejectsInvalidBootstrapExpressions", rejectsInvalidBootstrapExpressions},
        TestCase{"characterLiteralsRequireTheCharacterTable", characterLiteralsRequireTheCharacterTable},
        TestCase{"validatesArrayLiteralStorage", validatesArrayLiteralStorage},
        TestCase{"enforcesBootstrapExpressionLimits", enforcesBootstrapExpressionLimits},
        TestCase{"loadsFirstByteOfFromSmalltalkSource", loadsFirstByteOfFromSmalltalkSource},
        TestCase{"compilesScannerIndexFromSource", compilesScannerIndexFromSource},
        TestCase{"rejectsInvalidBootstrapScannerSource", rejectsInvalidBootstrapScannerSource},
        TestCase{"loadsSecondByteFromSmalltalkSource", loadsSecondByteFromSmalltalkSource},
        TestCase{"compilesThreeInputStatements", compilesThreeInputStatements},
        TestCase{"loadsReadByteFromSmalltalkSource", loadsReadByteFromSmalltalkSource},
        TestCase{"loadsReadLineFromSmalltalkSource", loadsReadLineFromSmalltalkSource},
        TestCase{"loadsWriteStringFromSmalltalkSource", loadsWriteStringFromSmalltalkSource},
        TestCase{"loadsPrintDigitOnFromSmalltalkSource", loadsPrintDigitOnFromSmalltalkSource},
        TestCase{"loadsPrintStringFromSmalltalkSource", loadsPrintStringFromSmalltalkSource},
        TestCase{"runsOneReplTurn", runsOneReplTurn},
        TestCase{"runsSmalltalkReplUntilEof", runsSmalltalkReplUntilEof},
        TestCase{"collectsDuringReplWithoutLosingState", collectsDuringReplWithoutLosingState},
        TestCase{"distinguishesUnaryAndKeywordPrintDigitSelectors", distinguishesUnaryAndKeywordPrintDigitSelectors},
        TestCase{"compilesExtendedGlobalReferences", compilesExtendedGlobalReferences},
        TestCase{"resolvesLocalsBeforeBootstrapClassNames", resolvesLocalsBeforeBootstrapClassNames},
        TestCase{"compilesIfTrueNilGuardInLoadedMethod", compilesIfTrueNilGuardInLoadedMethod},
        TestCase{"compilesIfTrueNilGuardInsideWhileTrue", compilesIfTrueNilGuardInsideWhileTrue},
        TestCase{"compilesIfTrueNilGuardWithExtendedSends", compilesIfTrueNilGuardWithExtendedSends},
        TestCase{"rejectsMalformedIfTrueNilGuard", rejectsMalformedIfTrueNilGuard},
        TestCase{"loadsSkipXsFromSmalltalkSource", loadsSkipXsFromSmalltalkSource},
        TestCase{"compilesWhileTrueWithMultipleBodyStatements", compilesWhileTrueWithMultipleBodyStatements},
        TestCase{"rejectsMalformedWhileTrueSource", rejectsMalformedWhileTrueSource},
        TestCase{"enforcesWhileTrueJumpRange", enforcesWhileTrueJumpRange},
        TestCase{"compilesWhileTrueWithExtendedLiterals", compilesWhileTrueWithExtendedLiterals},
        TestCase{"compilesExtendedTemporaryAccess", compilesExtendedTemporaryAccess},
        TestCase{"rejectsInvalidBootstrapMethodSource", rejectsInvalidBootstrapMethodSource},
        TestCase{"rejectsInvalidTemporaryDeclarations", rejectsInvalidTemporaryDeclarations},
        TestCase{"loadsBinaryPrimitiveMethodWithFallback", loadsBinaryPrimitiveMethodWithFallback},
        TestCase{"rejectsInvalidPrimitiveDeclarations", rejectsInvalidPrimitiveDeclarations},
        TestCase{"loadsBinaryMethodsOnTheirDeclaredClass", loadsBinaryMethodsOnTheirDeclaredClass},
        TestCase{"rejectsMissingOrUnknownMethodClass", rejectsMissingOrUnknownMethodClass},
        TestCase{"compilesLexicalSuperSends", compilesLexicalSuperSends},
        TestCase{"rejectsInvalidSuperAndKeywordSends", rejectsInvalidSuperAndKeywordSends},
        TestCase{"limitsMethodArgumentsAndKeywordSends", limitsMethodArgumentsAndKeywordSends},
        TestCase{"limitsLoadedMethodDepthAndJumpOffsets", limitsLoadedMethodDepthAndJumpOffsets},
        TestCase{"preservesNonInlinedBlockSends", preservesNonInlinedBlockSends},
        TestCase{"comparesTwoTemporariesInAnIdentityGuard", comparesTwoTemporariesInAnIdentityGuard},
        TestCase{"loadsClassHierarchyFromSource", loadsClassHierarchyFromSource},
        TestCase{"rejectsInvalidClassHierarchySourceBeforeRegistration", rejectsInvalidClassHierarchySourceBeforeRegistration},
        TestCase{"validatesSuperclassBeforeRuntimeClassRegistration", validatesSuperclassBeforeRuntimeClassRegistration},
        TestCase{"validatesQualifiedMethodDeclaration", validatesQualifiedMethodDeclaration},
        TestCase{"confinesMethodReplacementToTheSelectedClassAndSelector",
                 confinesMethodReplacementToTheSelectedClassAndSelector},
        TestCase{"compilesNativeClassReferencesBeforeBootstrappingGlobals", compilesNativeClassReferencesBeforeBootstrappingGlobals},
        TestCase{"limitsInstanceVariableOperands", limitsInstanceVariableOperands},
    };
    return st80::test::runTests(argc, argv, cases);
}
