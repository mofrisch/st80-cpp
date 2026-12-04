#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "interpreter_test_support.hpp"
#include "primitives.hpp"
#include "test_runner.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using st80::Heap;
using st80::test::expectResult;
using st80::test::literalAt;
using st80::test::returnLiteral;
using st80::test::returnTop;
using st80::test::sendOneAndReturn;
using st80::test::sendUnaryAndReturn;

void returnsClassFromPrimitive() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto fallbackResult = heap.newInstance({}, 0);

    // Give the fallback a distinct return value so the test can tell which path ran.
    const auto method = heap.newCompiledMethod(
        {}, std::array{fallbackResult}, returnLiteral, std::to_underlying(st80::Primitive::objectClass));
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);

    expectResult(heap, caller, klass, "The class primitive must return the receiver's class");
}

void comparesObjectIdentityOnReadOnlyHeap() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto other = heap.newInstance(klass, 0);
    const auto fallbackResult = heap.newInstance({}, 0);
    const auto method = heap.newCompiledMethod({}, std::array{fallbackResult}, returnLiteral, 110);
    heap.installMethod(klass, objects.identitySelector, method);

    const auto identical = heap.newCompiledMethod(
        {}, std::array{receiver, receiver, objects.identitySelector}, sendOneAndReturn);
    const auto distinct = heap.newCompiledMethod(
        {}, std::array{receiver, other, objects.identitySelector}, sendOneAndReturn);

    const auto again = st80::bootstrap(heap);
    if (again.trueObject != objects.trueObject || again.falseObject != objects.falseObject) {
        throw std::runtime_error("Repeated bootstrap must preserve the heap's Boolean objects");
    }
    expectResult(heap, identical, objects.trueObject, "Identity must return true for the same object");
    expectResult(heap, distinct, objects.falseObject, "Identity must return false for distinct instances");
}

void comparesSmallIntegerIdentityByValue() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto sameValue = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto differentValue = heap.newSmallInteger(objects.smallIntegerClass, -42);
    if (integer == sameValue) {
        throw std::runtime_error("Identity test requires separate heap boxes");
    }

    const auto expectIdentity = [&](st80::Oop receiver, st80::Oop argument, st80::Oop expected) {
        const auto caller = heap.newCompiledMethod(
            {}, std::array{receiver, argument, objects.identitySelector}, sendOneAndReturn);
        expectResult(heap, caller, expected, "SmallInteger identity must reflect immediate-value semantics");
    };
    expectIdentity(integer, sameValue, objects.trueObject);
    expectIdentity(integer, differentValue, objects.falseObject);
    expectIdentity(integer, objects.nilObject, objects.falseObject);
    expectIdentity(objects.nilObject, integer, objects.falseObject);
}

void declinesObjectIdentityWithoutBooleansOrWithWrongArity() {
    Heap heap;
    const auto receiver = heap.newInstance({}, 0);
    constexpr auto identity = st80::Primitive::objectIdentity;
    if (st80::tryPrimitive(heap, nullptr, identity, receiver, std::array{receiver})) {
        throw std::runtime_error("Identity must decline when the heap has no canonical Booleans");
    }

    static_cast<void>(st80::bootstrap(heap));
    if (st80::tryPrimitive(heap, nullptr, identity, receiver, {}) ||
        st80::tryPrimitive(heap, nullptr, identity, receiver, std::array{receiver, receiver})) {
        throw std::runtime_error("Identity must decline an incorrect argument count");
    }
}

void rejectsSmallIntegerAdditionOverflow() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array expressions{
        "9223372036854775807 + 1",
        "-9223372036854775808 + -1",
    };

    for (const auto* source : expressions) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        try {
            static_cast<void>(st80::executeMethod(heap, method));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == "SmallInteger addition overflow") {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected addition overflow for " + std::string{source});
    }
}

void declinesSmallIntegerAdditionForInvalidOperands() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto integer = heap.newSmallInteger(klass, 1);
    // Sharing the class isolates the heap format check from method dispatch.
    const auto ordinaryObject = heap.newInstance(klass, 0);
    constexpr auto addition = st80::Primitive::smallIntegerAdd;

    if (st80::tryPrimitive(heap, &heap, addition, integer, {}) ||
        st80::tryPrimitive(heap, &heap, addition, integer, std::array{integer, integer})) {
        throw std::runtime_error("SmallInteger addition must decline an incorrect argument count");
    }
    if (st80::tryPrimitive(heap, &heap, addition, ordinaryObject, std::array{integer})) {
        throw std::runtime_error("SmallInteger addition must decline a non-integer receiver");
    }
    if (st80::tryPrimitive(heap, &heap, addition, integer, std::array{ordinaryObject})) {
        throw std::runtime_error("SmallInteger addition must decline a non-integer argument");
    }
}

void rejectsSmallIntegerAdditionOnReadOnlyHeap() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, "1 + 2");

    try {
        static_cast<void>(st80::executeMethod(std::as_const(heap), method));
    } catch (const std::runtime_error& error) {
        if (std::string_view{error.what()} == "SmallInteger addition requires a mutable heap") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected SmallInteger addition to require a mutable heap");
}

void acceptsSmallIntegerAdditionAtBothBounds() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    constexpr std::array bounds{
        std::numeric_limits<std::int64_t>::min(),
        std::numeric_limits<std::int64_t>::max(),
    };

    for (const auto bound : bounds) {
        const auto step = bound < 0 ? -1 : 1;
        const auto receiver = heap.newSmallInteger(klass, bound - step);
        const auto argument = heap.newSmallInteger(klass, step);
        const auto result = st80::tryPrimitive(
            heap, &heap, st80::Primitive::smallIntegerAdd, receiver, std::array{argument});
        if (!result || heap.classOf(*result) != klass || heap.smallIntegerValue(*result) != bound) {
            throw std::runtime_error("SmallInteger addition must accept the boundary result " +
                                     std::to_string(bound));
        }
    }
}

void declinesSmallIntegerEqualityForInvalidOperands() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, 10);
    const auto ordinaryObject = heap.newInstance(objects.smallIntegerClass, 0);
    constexpr auto equal = st80::Primitive::smallIntegerEqual;

    if (st80::tryPrimitive(heap, nullptr, equal, integer, {}) ||
        st80::tryPrimitive(heap, nullptr, equal, integer, std::array{integer, integer})) {
        throw std::runtime_error("SmallInteger equality must decline an incorrect argument count");
    }
    if (st80::tryPrimitive(heap, nullptr, equal, ordinaryObject, std::array{integer})) {
        throw std::runtime_error("SmallInteger equality must decline a non-integer receiver");
    }
    if (st80::tryPrimitive(heap, nullptr, equal, integer, std::array{ordinaryObject})) {
        throw std::runtime_error("SmallInteger equality must decline a non-integer argument");
    }
}

st80::Oop makeNextByteCaller(Heap& heap, const st80::BootstrapObjects& objects) {
    return heap.newCompiledMethod(
        {}, std::array{objects.standardInput, objects.nextByteSelector}, sendUnaryAndReturn);
}

template <typename Error = std::runtime_error, typename Operation>
void expectPrimitiveError(Operation operation, std::string_view expected) {
    try {
        operation();
    } catch (const Error& error) {
        if (error.what() == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected primitive to report: " + std::string{expected});
}

void rejectsInvalidClassReflectionInvocations() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    for (const auto primitive : {st80::Primitive::className, st80::Primitive::classSuperclass}) {
        if (st80::tryPrimitive(heap, &heap, primitive, objects.classClass, std::array{objects.nilObject}) ||
            st80::tryPrimitive(heap, &heap, primitive, objects.nilObject, {}) ||
            st80::tryPrimitive(heap, &heap, primitive, st80::Oop{}, {})) {
            throw std::runtime_error("Class reflection must decline arguments and non-class receivers");
        }
    }
    const auto method = st80::compileBootstrapExpression(heap, objects, "SmallInteger name");
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(std::as_const(heap), method));
    }, "Class name requires a mutable heap");
}

void internsOrdinaryClassNamesAsSymbols() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto nameOf = [&](st80::Oop klass) {
        const auto caller = heap.newCompiledMethod(
            {}, std::array{klass, objects.classNameSelector}, sendUnaryAndReturn);
        return st80::executeMethod(heap, caller);
    };
    const auto name = nameOf(objects.smallIntegerClass);
    if (name != heap.internSymbol("SmallInteger") || heap.classOf(name) != heap.findClass("Symbol") ||
        heap.stringValue(name) != "SmallInteger") {
        throw std::runtime_error("A named class must answer its interned Symbol");
    }

    const auto metaclassName = nameOf(heap.classOf(objects.smallIntegerClass));
    if (heap.classOf(metaclassName) != objects.stringClass || heap.stringValue(metaclassName) != "SmallInteger class") {
        throw std::runtime_error("A metaclass must display the name of its class side");
    }
}

void readsPointerFieldsByOneBasedIndex() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = heap.lookupMethod(objects.objectClass, objects.instVarAtSelector);
    if (!method || heap.primitiveNumber(*method) != 73) {
        throw std::runtime_error("Object instVarAt: must use Blue Book primitive 73");
    }

    const auto instance = heap.newInstance(objects.objectClass, 3);
    const auto classObject = heap.newClass("PointerSlotFixture", objects.classClass, objects.objectClass, 1);
    heap.fields(instance)[0] = objects.trueObject;
    heap.fields(instance)[1] = objects.nilObject;
    heap.fields(classObject)[0] = objects.falseObject;
    const auto expectField = [&](st80::Oop receiver, std::int64_t field, st80::Oop expected) {
        const auto index = heap.newSmallInteger(objects.smallIntegerClass, field);
        const auto caller = heap.newCompiledMethod(
            {}, std::array{receiver, index, objects.instVarAtSelector}, sendOneAndReturn);
        expectResult(heap, caller, expected, "instVarAt: must return the original reference in the indexed field");
    };
    expectField(instance, 1, objects.trueObject);
    expectField(instance, 2, objects.nilObject);
    expectField(instance, 3, {});
    expectField(classObject, 1, objects.falseObject);
}

void declinesUnsupportedInstanceVariableReads() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto instance = heap.newInstance(objects.objectClass, 1);
    const auto string = heap.newString(objects.stringClass, "x");
    const auto index = heap.newSmallInteger(objects.smallIntegerClass, 1);
    constexpr auto instVarAt = st80::Primitive::objectInstVarAt;
    if (st80::tryPrimitive(heap, nullptr, instVarAt, instance, {}) ||
        st80::tryPrimitive(heap, nullptr, instVarAt, instance, std::array{index, index}) ||
        st80::tryPrimitive(heap, nullptr, instVarAt, instance, std::array{objects.nilObject}) ||
        st80::tryPrimitive(heap, nullptr, instVarAt, string, std::array{index}) ||
        st80::tryPrimitive(heap, nullptr, instVarAt, index, std::array{index}) ||
        st80::tryPrimitive(heap, nullptr, instVarAt, {}, std::array{index})) {
        throw std::runtime_error("instVarAt: must decline unsupported receivers, arguments or arity");
    }

    for (const auto invalid : {std::int64_t{0}, std::int64_t{-1}, std::int64_t{2},
                               std::numeric_limits<std::int64_t>::max()}) {
        const auto invalidIndex = heap.newSmallInteger(objects.smallIntegerClass, invalid);
        if (st80::tryPrimitive(heap, nullptr, instVarAt, instance, std::array{invalidIndex})) {
            throw std::runtime_error("instVarAt: must decline an index outside the pointer fields");
        }
    }
}

void validatesSmallIntegerSubtractionBounds() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
    constexpr std::array boundaries{
        std::pair{"-9223372036854775807 - 1", minimum},
        std::pair{"-1 - -9223372036854775808", maximum},
        std::pair{"-9223372036854775808 - -9223372036854775808", std::int64_t{0}},
    };
    for (const auto& [source, expected] : boundaries) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        const auto result = st80::executeMethod(heap, method);
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expected) {
            throw std::runtime_error("SmallInteger subtraction must accept its boundary results");
        }
    }
    for (const auto* source : {"-9223372036854775808 - 1", "9223372036854775807 - -1"}) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        expectPrimitiveError<std::overflow_error>([&] {
            static_cast<void>(st80::executeMethod(heap, method));
        }, "SmallInteger subtraction overflow");
    }
    const auto method = st80::compileBootstrapExpression(heap, objects, "42-1");
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(std::as_const(heap), method));
    }, "SmallInteger subtraction requires a mutable heap");
}

void validatesSmallIntegerMultiplication() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
    constexpr std::array cases{
        std::pair{"9223372036854775807 * 1", maximum},
        std::pair{"-4611686018427387904 * 2", minimum},
        std::pair{"1 * -9223372036854775808", minimum},
        std::pair{"-9223372036854775808 * 0", std::int64_t{0}},
        std::pair{"-7 * -6", std::int64_t{42}},
    };
    for (const auto& [source, expected] : cases) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        const auto result = st80::executeMethod(heap, method);
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expected) {
            throw std::runtime_error("SmallInteger multiplication must accept its boundary results");
        }
    }

    for (const auto* source : {"9223372036854775807 * 2", "-9223372036854775808 * -1", "-9223372036854775808 * 2"}) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        expectPrimitiveError<std::overflow_error>([&] {
            static_cast<void>(st80::executeMethod(heap, method));
        }, "SmallInteger multiplication overflow");
    }

    const auto method = st80::compileBootstrapExpression(heap, objects, "6*7");
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(std::as_const(heap), method));
    }, "SmallInteger multiplication requires a mutable heap");

    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, 7);
    constexpr auto multiply = st80::Primitive::smallIntegerMultiply;
    if (st80::tryPrimitive(heap, &heap, multiply, integer, {}) ||
        st80::tryPrimitive(heap, &heap, multiply, objects.nilObject, std::array{integer}) ||
        st80::tryPrimitive(heap, &heap, multiply, integer, std::array{objects.nilObject})) {
        throw std::runtime_error("SmallInteger multiplication must decline invalid operands");
    }
}

void dividesSmallIntegersRoundingDown() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = [&](std::int64_t value) { return heap.newSmallInteger(objects.smallIntegerClass, value); };
    using st80::Primitive;
    struct DivisionCase {
        std::int64_t dividend;
        std::int64_t divisor;
        std::int64_t quotient;
        std::int64_t remainder;
    };
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    constexpr std::array cases{
        DivisionCase{43, 10, 4, 3},
        DivisionCase{-43, 10, -5, 7},
        DivisionCase{43, -10, -5, -7},
        DivisionCase{-43, -10, 4, -3},
        DivisionCase{10, 10, 1, 0},
        DivisionCase{minimum, 10, -922337203685477581LL, 2},
        DivisionCase{1, minimum, -1, minimum + 1},
    };
    for (const auto& [dividend, divisor, quotient, remainder] : cases) {
        const auto receiver = integer(dividend);
        const std::array arguments{integer(divisor)};
        const std::array expected{
            std::pair{Primitive::smallIntegerFloorDivide, quotient},
            std::pair{Primitive::smallIntegerModulo, remainder},
        };
        for (const auto& [primitive, value] : expected) {
            const auto result = st80::tryPrimitive(heap, &heap, primitive, receiver, arguments);
            if (!result || heap.classOf(*result) != objects.smallIntegerClass || heap.smallIntegerValue(*result) != value) {
                throw std::runtime_error("Expected a SmallInteger floor quotient or remainder for " +
                                         std::to_string(dividend) + " and " + std::to_string(divisor));
            }
        }
    }

    const auto remainder = st80::tryPrimitive(
        heap, &heap, Primitive::smallIntegerModulo, integer(minimum), std::array{integer(-1)});
    if (!remainder || heap.smallIntegerValue(*remainder) != 0) {
        throw std::runtime_error("The minimum SmallInteger is divisible by -1");
    }
}

void validatesSmallIntegerDivision() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = [&](std::int64_t value) { return heap.newSmallInteger(objects.smallIntegerClass, value); };
    const auto receiver = integer(42);
    const auto zero = integer(0);
    const auto ordinaryObject = heap.newInstance(objects.smallIntegerClass, 0);
    using st80::Primitive;
    for (const auto primitive : {Primitive::smallIntegerFloorDivide, Primitive::smallIntegerModulo}) {
        if (st80::tryPrimitive(heap, &heap, primitive, receiver, {}) ||
            st80::tryPrimitive(heap, &heap, primitive, ordinaryObject, std::array{receiver}) ||
            st80::tryPrimitive(heap, &heap, primitive, receiver, std::array{ordinaryObject})) {
            throw std::runtime_error("SmallInteger division must decline invalid operands");
        }
        expectPrimitiveError([&] {
            static_cast<void>(st80::tryPrimitive(heap, nullptr, primitive, receiver, std::array{receiver}));
        }, "SmallInteger division requires a mutable heap");
        expectPrimitiveError<std::domain_error>([&] {
            static_cast<void>(st80::tryPrimitive(heap, &heap, primitive, receiver, std::array{zero}));
        }, "SmallInteger division by zero");
    }

    const auto minimum = integer(std::numeric_limits<std::int64_t>::min());
    const auto minusOne = integer(-1);
    expectPrimitiveError<std::overflow_error>([&] {
        static_cast<void>(st80::tryPrimitive(
            heap, &heap, Primitive::smallIntegerFloorDivide, minimum, std::array{minusOne}));
    }, "SmallInteger floor division overflow");
}

void dividesSmallIntegersRoundingTowardZero() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = heap.lookupMethod(objects.smallIntegerClass, objects.quotientSelector);
    if (!method || heap.primitiveNumber(*method) != 13) {
        throw std::runtime_error("SmallInteger quo: must use Blue Book primitive 13");
    }

    struct QuotientCase {
        std::int64_t dividend;
        std::int64_t divisor;
        std::int64_t quotient;
    };
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    constexpr std::array cases{
        QuotientCase{43, 10, 4},
        QuotientCase{-43, 10, -4},
        QuotientCase{43, -10, -4},
        QuotientCase{-43, -10, 4},
        QuotientCase{-1, 2, 0},
        QuotientCase{minimum, 1, minimum},
    };
    for (const auto& test : cases) {
        const auto receiver = heap.newSmallInteger(objects.smallIntegerClass, test.dividend);
        const auto argument = heap.newSmallInteger(objects.smallIntegerClass, test.divisor);
        const auto caller = heap.newCompiledMethod(
            {}, std::array{receiver, argument, objects.quotientSelector}, sendOneAndReturn);
        const auto result = st80::executeMethod(heap, caller);
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != test.quotient) {
            throw std::runtime_error("SmallInteger quo: must truncate toward zero");
        }
    }
}

void fallsBackWhenSmallIntegerQuotientCannotBeRepresented() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto minimum = std::numeric_limits<std::int64_t>::min();
    const auto dividend = heap.newSmallInteger(klass, minimum);
    constexpr std::array returnArgument{
        static_cast<std::byte>(st80::Opcode::pushTemporary), st80::test::returnTop,
    };
    const auto method = heap.newCompiledMethod(
        {}, {}, returnArgument, std::to_underlying(st80::Primitive::smallIntegerQuotient), 1);
    heap.installMethod(klass, selector, method);

    for (const auto divisor : {0, -1}) {
        const auto argument = heap.newSmallInteger(klass, divisor);
        const auto caller = heap.newCompiledMethod(
            {}, std::array{dividend, argument, selector}, sendOneAndReturn);
        if (st80::executeMethod(heap, caller) != argument) {
            throw std::runtime_error("Failed SmallInteger quo: must pass its argument to the fallback");
        }
    }
}

void readsBytesAndReturnsNilAtEndOfInput() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto caller = makeNextByteCaller(heap, objects);
    const std::string bytes{'1', ' ', '+', ' ', '2', '\n', '\n', '\0', '\xff'};
    std::istringstream input{bytes};
    const st80::TerminalInput terminalInput{input, objects.smallIntegerClass, objects.nilObject};

    for (const auto byte : bytes) {
        const auto result = st80::executeMethod(heap, caller, terminalInput);
        if (heap.classOf(result) != objects.smallIntegerClass ||
            heap.smallIntegerValue(result) != static_cast<unsigned char>(byte)) {
            throw std::runtime_error("nextByte must preserve the byte value in a SmallInteger");
        }
    }

    const auto end = st80::executeMethod(heap, caller, terminalInput);
    if (objects.nilObject == st80::Oop{} || end != objects.nilObject) {
        throw std::runtime_error("nextByte must return the bootstrap nil object at end of input");
    }
}

void detectsEndOfInputByNilIdentity() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    // Send nextByte to standardInput, then send == with nil as its argument.
    constexpr std::array code{
        std::byte{0x20}, std::byte{0xD1}, std::byte{0x22}, std::byte{0xE3}, std::byte{0x7C},
    };
    const auto caller = heap.newCompiledMethod({},
        std::array{objects.standardInput, objects.nextByteSelector, objects.nilObject,
                   objects.identitySelector}, code);
    std::istringstream input{"x"};
    const st80::TerminalInput terminalInput{input, objects.smallIntegerClass, objects.nilObject};

    if (st80::executeMethod(heap, caller, terminalInput) != objects.falseObject) {
        throw std::runtime_error("nextByte == nil must return the canonical false for an input byte");
    }
    if (st80::executeMethod(heap, caller, terminalInput) != objects.trueObject) {
        throw std::runtime_error("nextByte == nil must return the canonical true at end of input");
    }
}

void detectsLineFeedBySmallIntegerEquality() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto equalityMethod = heap.lookupMethod(objects.smallIntegerClass, objects.equalitySelector);
    if (!equalityMethod || heap.primitiveNumber(*equalityMethod) != 7) {
        throw std::runtime_error("SmallInteger equality must use Blue Book primitive 7");
    }

    // Send nextByte to standardInput, then send = with 10 as its argument.
    constexpr std::array code{
        std::byte{0x20}, std::byte{0xD1}, std::byte{0x22}, std::byte{0xE3}, std::byte{0x7C},
    };
    const auto lineFeed = heap.newSmallInteger(objects.smallIntegerClass, 10);
    const auto caller = heap.newCompiledMethod({},
        std::array{objects.standardInput, objects.nextByteSelector, lineFeed, objects.equalitySelector}, code);
    std::istringstream input{"x\n"};
    const st80::TerminalInput terminalInput{input, objects.smallIntegerClass, objects.nilObject};

    if (st80::executeMethod(heap, caller, terminalInput) != objects.falseObject) {
        throw std::runtime_error("nextByte = 10 must return the canonical false for x");
    }
    if (st80::executeMethod(heap, caller, terminalInput) != objects.trueObject) {
        throw std::runtime_error("nextByte = 10 must return the canonical true for a line feed");
    }
}

void rejectsNextByteOnFailedInput() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto caller = makeNextByteCaller(heap, objects);
    const std::array states{std::ios::failbit, std::ios::badbit | std::ios::eofbit};

    for (const auto state : states) {
        std::istringstream input;
        input.setstate(state);
        const st80::TerminalInput terminalInput{input, objects.smallIntegerClass, objects.nilObject};
        expectPrimitiveError([&] {
            static_cast<void>(st80::executeMethod(heap, caller, terminalInput));
        }, "nextByte failed to read from the input stream");
    }
}

void rejectsInvalidNextByteInvocation() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto caller = makeNextByteCaller(heap, objects);
    std::istringstream input{"1 + 2\n"};
    const st80::TerminalInput terminalInput{input, objects.smallIntegerClass, objects.nilObject};
    constexpr auto nextByte = st80::Primitive::nextByte;
    constexpr auto message = "nextByte requires a mutable heap and an input stream";

    if (st80::tryPrimitive(heap, &heap, nextByte, objects.standardInput,
                           std::array{objects.nilObject}, &terminalInput)) {
        throw std::runtime_error("nextByte must decline an incorrect argument count");
    }

    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(heap, caller));
    }, message);
    expectPrimitiveError([&] {
        static_cast<void>(st80::tryPrimitive(
            heap, nullptr, nextByte, objects.standardInput, {}, &terminalInput));
    }, message);

    if (input.peek() != '1') {
        throw std::runtime_error("A rejected nextByte invocation must leave the input untouched");
    }
}

st80::Oop makeTerminalWriteCaller(Heap& heap, const st80::BootstrapObjects& objects, st80::Oop byte) {
    return heap.newCompiledMethod(
        {}, std::array{objects.standardOutput, byte, objects.nextPutByteSelector}, sendOneAndReturn);
}

void writesBytesToStandardOutput() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array cases{
        std::pair{std::array{51, 10}, std::string_view{"3\n"}},
        std::pair{std::array{0, 255}, std::string_view{"\0\xff", 2}},
    };

    for (const auto& [values, expected] : cases) {
        std::ostringstream output;
        for (const auto value : values) {
            const auto byte = heap.newSmallInteger(objects.smallIntegerClass, value);
            const auto caller = makeTerminalWriteCaller(heap, objects, byte);
            if (st80::executeMethod(heap, caller, output) != byte) {
                throw std::runtime_error("Terminal nextPutByte: must return the original byte Oop");
            }
        }
        if (output.str() != expected) {
            throw std::runtime_error("Terminal nextPutByte: must write the exact bytes in order");
        }
    }
}

void rejectsInvalidTerminalWriteOperands() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    std::ostringstream output;
    constexpr auto writeByte = st80::Primitive::terminalOutputNextPutByte;
    if (st80::tryPrimitive(heap, &heap, writeByte, objects.standardOutput, {}, nullptr, &output) ||
        st80::tryPrimitive(heap, &heap, writeByte, objects.standardOutput,
                           std::array{objects.nilObject}, nullptr, &output)) {
        throw std::runtime_error("Terminal nextPutByte: must decline invalid arity and non-integer arguments");
    }

    for (const auto value : {-1, 256}) {
        const auto byte = heap.newSmallInteger(objects.smallIntegerClass, value);
        const auto caller = makeTerminalWriteCaller(heap, objects, byte);
        expectPrimitiveError<std::out_of_range>([&] {
            static_cast<void>(st80::executeMethod(heap, caller, output));
        }, "nextPutByte: requires a byte from 0 to 255");
    }
    if (!output.str().empty()) {
        throw std::runtime_error("Rejected terminal writes must leave the output untouched");
    }
}

void rejectsUnavailableTerminalOutput() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto byte = heap.newSmallInteger(objects.smallIntegerClass, 51);
    const auto caller = makeTerminalWriteCaller(heap, objects, byte);
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(heap, caller));
    }, "nextPutByte: requires an output stream");

    std::ostringstream output;
    output.setstate(std::ios::badbit);
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(heap, caller, output));
    }, "nextPutByte: failed to write to the output stream");
}

void returnsStringSizeAsSmallInteger() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto size = heap.lookupMethod(objects.stringClass, objects.sizeSelector);
    if (!size || heap.primitiveNumber(*size) != 62) {
        throw std::runtime_error("String size must use Blue Book primitive 62");
    }
    const auto again = st80::bootstrap(heap);
    if (again.smallIntegerClass != objects.smallIntegerClass) {
        throw std::runtime_error("Repeated bootstrap must preserve the heap's SmallInteger class");
    }
    constexpr std::array cases{
        std::pair{std::string_view{}, 0},
        std::pair{std::string_view{"abc"}, 3},
        std::pair{std::string_view{"a\0b", 3}, 3},
    };
    for (const auto& [text, expected] : cases) {
        const auto string = heap.newString(objects.stringClass, text);
        const auto caller = heap.newCompiledMethod(
            {}, std::array{string, objects.sizeSelector}, sendUnaryAndReturn);
        const auto result = st80::executeMethod(heap, caller);
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expected) {
            throw std::runtime_error("String size must return its byte count as a bootstrapped SmallInteger");
        }
    }
}

void rejectsInvalidStringSizeInvocation() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto string = heap.newString(objects.stringClass, "abc");
    constexpr auto size = st80::Primitive::size;
    if (st80::tryPrimitive(heap, &heap, size, string, std::array{objects.nilObject}) ||
        st80::tryPrimitive(heap, &heap, size, objects.nilObject, {})) {
        throw std::runtime_error("String size must decline extra arguments and non-String receivers");
    }

    const auto caller = heap.newCompiledMethod({}, std::array{string, objects.sizeSelector}, sendUnaryAndReturn);
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(std::as_const(heap), caller));
    }, "String size requires a mutable heap");
}

void evaluatesBootstrapExpressionsFromStrings() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    static_cast<void>(st80::bootstrap(heap)); // The original evaluate method retains its selector bindings.
    constexpr std::array cases{
        std::pair{"1 + 2", std::optional{3}},
        std::pair{"42 yourself", std::optional{42}},
        std::pair{"true ifTrue: [ 42 ]", std::optional{42}},
        std::pair{"false ifTrue: [ 42 ]", std::optional<int>{}},
    };
    for (const auto& [source, expected] : cases) {
        const auto string = heap.newString(objects.stringClass, source);
        const auto caller = heap.newCompiledMethod(
            {}, std::array{string, objects.evaluateSelector}, sendUnaryAndReturn);
        const auto result = st80::executeMethod(heap, caller);
        if (expected) {
            if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != *expected) {
                throw std::runtime_error("String evaluate must return the SmallInteger produced by the source");
            }
        } else if (result != objects.nilObject) {
            throw std::runtime_error("String evaluate must preserve the identity of the bootstrapped nil");
        }
    }
}

void rejectsInvalidBootstrapEvaluateInvocation() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto string = heap.newString(objects.stringClass, "1 + 2");
    constexpr auto evaluate = st80::Primitive::bootstrapEvaluate;
    const auto method = heap.lookupMethod(objects.stringClass, objects.evaluateSelector);
    if (!method ||
        st80::tryPrimitive(heap, &heap, evaluate, string, std::array{objects.nilObject}, nullptr, nullptr, *method) ||
        st80::tryPrimitive(heap, &heap, evaluate, objects.nilObject, {}, nullptr, nullptr, *method) ||
        st80::tryPrimitive(heap, &heap, evaluate, string, {})) {
        throw std::runtime_error("String evaluate requires a String, no arguments, and an installed method");
    }

    const auto caller = heap.newCompiledMethod({}, std::array{string, objects.evaluateSelector}, sendUnaryAndReturn);
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(std::as_const(heap), caller));
    }, "String evaluate requires a mutable heap");

    const auto unbound = heap.newCompiledMethod({}, {}, {}, std::to_underlying(evaluate));
    expectPrimitiveError([&] {
        static_cast<void>(st80::tryPrimitive(heap, &heap, evaluate, string, {}, nullptr, nullptr, unbound));
    }, "String evaluate requires bootstrap expression bindings");
}

void compilesMethodsInTheReceivingClass() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    st80::loadBootstrapClasses(heap, "Object subclass: #CompileTarget instanceVariableNames: 'stored'.");
    const auto klass = heap.findClass("CompileTarget").value();
    const auto compile = heap.findSymbol("compile:").value();
    const auto basicCompile = heap.findSymbol("basicCompile:").value();
    const auto compiler = heap.lookupMethod(heap.classOf(klass), basicCompile).value();
    if (heap.primitiveNumber(compiler) != 148) {
        throw std::runtime_error("Behavior compile: must use the bootstrap compilation primitive");
    }

    const auto source = heap.newString(objects.stringClass, "storedValue ^stored");
    const auto install = heap.newCompiledMethod({}, std::array{klass, source, compile}, sendOneAndReturn);
    const auto selector = st80::executeMethod(heap, install);
    if (heap.findSymbol("storedValue") != selector ||
        !heap.lookupMethod(klass, selector) || heap.lookupMethod(objects.objectClass, selector)) {
        throw std::runtime_error("Behavior compile: must install on the receiving class and return its selector");
    }

    const auto receiver = heap.instantiate(klass).value();
    const auto value = heap.newSmallInteger(objects.smallIntegerClass, 42);
    heap.fields(receiver).front() = value;
    const auto read = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);
    expectResult(heap, read, value, "The compiler must resolve instance variables in the receiving class");
}

void rejectsInvalidBootstrapCompileInvocations() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto klass = objects.smallIntegerClass;
    const auto compile = heap.findSymbol("compile:").value();
    const auto basicCompile = heap.findSymbol("basicCompile:").value();
    const auto method = heap.lookupMethod(heap.classOf(klass), basicCompile).value();
    const auto source = heap.newString(objects.stringClass, "probeValue ^1");
    constexpr auto primitive = st80::Primitive::bootstrapCompileMethod;

    if (st80::tryPrimitive(heap, &heap, primitive, klass, {}, nullptr, nullptr, method) ||
        st80::tryPrimitive(heap, &heap, primitive, klass, std::array{source, source}, nullptr, nullptr, method) ||
        st80::tryPrimitive(heap, &heap, primitive, objects.nilObject, std::array{source}, nullptr, nullptr, method) ||
        st80::tryPrimitive(heap, &heap, primitive, klass, std::array{objects.nilObject}, nullptr, nullptr, method) ||
        st80::tryPrimitive(heap, &heap, primitive, klass, std::array{source})) {
        throw std::runtime_error("Behavior compile: requires a class, one String argument, and an installed method");
    }

    const auto caller = heap.newCompiledMethod({}, std::array{klass, source, compile}, sendOneAndReturn);
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(std::as_const(heap), caller));
    }, "Behavior compile: requires a mutable heap");

    const auto unbound = heap.newCompiledMethod({}, {}, {}, std::to_underlying(primitive));
    expectPrimitiveError([&] {
        static_cast<void>(st80::tryPrimitive(heap, &heap, primitive, klass, std::array{source}, nullptr, nullptr, unbound));
    }, "Behavior compile: requires bootstrap compiler bindings");

    const auto wrongType = heap.newCompiledMethod({}, std::array{klass, objects.nilObject, compile}, sendOneAndReturn);
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(heap, wrongType));
    }, "Quelltext muss ein String sein");

    const auto invalid = heap.newString(objects.stringClass, "probeValue ^(self");
    const auto invalidCaller = heap.newCompiledMethod({}, std::array{klass, invalid, compile}, sendOneAndReturn);
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(heap, invalidCaller));
    }, "Ungültige Methode: Expected a closing parenthesis");
}

st80::Oop subclassSend(Heap& heap, st80::Oop superclass, st80::Oop name, st80::Oop instanceVariables) {
    const auto subclass = heap.findSymbol("subclass:instanceVariableNames:").value();
    constexpr std::array sendTwoAndReturn{
        literalAt(0), literalAt(1), literalAt(2), std::byte{0xF3}, returnTop,
    };
    return heap.newCompiledMethod({}, std::array{superclass, name, instanceVariables, subclass}, sendTwoAndReturn);
}

void definesSubclassesWithInheritedFieldsAndMetaclasses() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto parent = st80::executeMethod(heap, subclassSend(
        heap, objects.objectClass, heap.internSymbol("RuntimeParent"),
        heap.newString(objects.stringClass, "parentValue")));
    const auto child = st80::executeMethod(heap, subclassSend(
        heap, parent, heap.internSymbol("RuntimeChild"), heap.newString(objects.stringClass, "childValue")));
    const auto metaclass = heap.classOf(child);
    if (heap.findClass("RuntimeChild") != child || heap.superclassOf(child) != parent ||
        heap.findClass("RuntimeChild class") != metaclass ||
        heap.superclassOf(metaclass) != heap.classOf(parent) ||
        heap.classOf(metaclass) != heap.findClass("Metaclass").value()) {
        throw std::runtime_error("A new class and its metaclass must extend their respective inheritance chains");
    }

    const auto names = heap.instanceVariableNames(child);
    if (names.size() != 2 || names[0] != "parentValue" || names[1] != "childValue") {
        throw std::runtime_error("The subclass layout must retain inherited slots before its own");
    }
    const auto create = st80::compileBootstrapExpression(heap, objects, "RuntimeChild new");
    const auto instance = st80::executeMethod(heap, create);
    const auto fields = heap.fields(instance);
    if (heap.classOf(instance) != child || fields.size() != 2 ||
        fields[0] != objects.nilObject || fields[1] != objects.nilObject) {
        throw std::runtime_error("Instances of the newly bound class must initialize all slots to nil");
    }

    const auto lookup = st80::compileBootstrapExpression(heap, objects, "Smalltalk at: #RuntimeChild");
    if (st80::executeMethod(heap, lookup) != child) {
        throw std::runtime_error("The Smalltalk binding must identify the newly created class");
    }
}

void rejectsClassDefinitionsWithoutChangingBindings() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto parentName = heap.internSymbol("RuntimeParent");
    const auto inherited = heap.newString(objects.stringClass, "inherited");
    const auto parent = st80::executeMethod(heap, subclassSend(heap, objects.objectClass, parentName, inherited));
    const auto originalMetaclass = heap.classOf(parent);

    const auto stored = [&](std::string_view name, std::string_view selector) {
        const auto lookup = st80::compileBootstrapExpression(
            heap, objects, std::string{"Smalltalk "} + std::string{selector} + " #'" + std::string{name} + "'");
        return st80::executeMethod(heap, lookup);
    };
    const auto reject = [&](std::string_view name, std::string_view fields,
                            std::string_view diagnostic = "Ungültige Klassendefinition: ") {
        const auto send = subclassSend(heap, parent, heap.internSymbol(name), heap.newString(objects.stringClass, fields));
        try {
            static_cast<void>(st80::executeMethod(heap, send));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()}.starts_with(diagnostic)) {
                return;
            }
            throw;
        }
        throw std::runtime_error("Expected the runtime subclass definition to fail");
    };

    constexpr std::array invalidDefinitions{
        std::pair{"", "valid"},
        std::pair{"1Counter", "valid"},
        std::pair{"lowercaseClass", "valid"},
        std::pair{"Counter With Space", "valid"},
        std::pair{"RepeatedSlot", "value value"},
        std::pair{"InheritedSlot", "valid inherited"},
        std::pair{"InvalidSlot", "nil"},
    };
    for (const auto& [name, fields] : invalidDefinitions) {
        reject(name, fields);
        if (heap.findClass(name) || heap.findClass(std::string{name} + " class") ||
            stored(name, "includesKey:") != objects.falseObject) {
            throw std::runtime_error("Rejecting a subclass must leave no class, metaclass, or Smalltalk binding");
        }
    }

    reject("RuntimeParent", "other", "Globaler Name bereits vergeben");
    const auto parentFields = heap.instanceVariableNames(parent);
    if (heap.findClass("RuntimeParent") != parent ||
        heap.findClass("RuntimeParent class") != originalMetaclass ||
        stored("RuntimeParent", "at:") != parent ||
        parentFields.size() != 1 || parentFields.front() != "inherited") {
        throw std::runtime_error("Rejecting a duplicate class name must preserve the existing definition");
    }

    const auto bind = st80::compileBootstrapExpression(heap, objects, "Smalltalk at: #Occupied put: 41");
    const auto occupiedValue = st80::executeMethod(heap, bind);
    reject("Occupied", "", "Globaler Name bereits vergeben");
    if (heap.findClass("Occupied") || heap.findClass("Occupied class") || stored("Occupied", "at:") != occupiedValue) {
        throw std::runtime_error("A global name bound to a value must not be taken by a new class");
    }
}

void declinesInvalidBootstrapSubclassInvocations() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto name = heap.internSymbol("RuntimeClass");
    const auto names = heap.newString(objects.stringClass, "value");
    const auto basicSubclass = heap.findSymbol("basicSubclass:instanceVariableNames:").value();
    const auto method = heap.lookupMethod(heap.classOf(objects.objectClass), basicSubclass).value();
    constexpr auto primitive = st80::Primitive::bootstrapDefineSubclass;
    const std::array valid{name, names};

    const auto trySubclass = [&](st80::Oop receiver, std::span<const st80::Oop> arguments) {
        return st80::tryPrimitive(heap, &heap, primitive, receiver, arguments, nullptr, nullptr, method);
    };
    if (heap.primitiveNumber(method) != std::to_underlying(primitive) ||
        trySubclass(objects.objectClass, {}) || trySubclass(objects.nilObject, valid) ||
        trySubclass(objects.objectClass, std::array{names, names}) ||
        trySubclass(objects.objectClass, std::array{name, objects.nilObject})) {
        throw std::runtime_error("Class creation primitive must require a class, Symbol name, and String layout");
    }
    expectPrimitiveError([&] {
        static_cast<void>(st80::tryPrimitive(
            heap, nullptr, primitive, objects.objectClass, valid, nullptr, nullptr, method));
    }, "Class subclass: requires a mutable heap");
    expectPrimitiveError([&] {
        static_cast<void>(trySubclass(heap.classOf(objects.objectClass), valid));
    }, "Ungültige Klassendefinition: Expected an ordinary superclass");
    if (heap.findClass("RuntimeClass")) {
        throw std::runtime_error("A rejected primitive call must not create the class");
    }
}

void declinesSubclassDefinitionBeforeBootstrap() {
    Heap heap;
    const auto superclass = heap.newClass("Root", {});
    const auto name = heap.internSymbol("Child");
    const auto layout = heap.newString({}, "value");

    if (st80::tryPrimitive(heap, &heap, st80::Primitive::bootstrapDefineSubclass,
                          superclass, std::array{name, layout}) || heap.findClass("Child")) {
        throw std::runtime_error("Subclass definition must fall back while the bootstrap objects are absent");
    }
}

void returnsInvalidExpressionForRejectedSource() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    static_cast<void>(st80::bootstrap(heap));
    for (const auto* source : {"1 +", "invalid", "9223372036854775808", "(true", "true ifTrue: 42"}) {
        const auto string = heap.newString(objects.stringClass, source);
        const auto caller = heap.newCompiledMethod(
            {}, std::array{string, objects.evaluateSelector}, sendUnaryAndReturn);
        if (st80::executeMethod(heap, caller) != objects.invalidExpression) {
            throw std::runtime_error("String evaluate must return the bootstrap error object for " + std::string{source});
        }
    }
}

void propagatesBootstrapEvaluationRuntimeErrors() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto string = heap.newString(objects.stringClass, "9223372036854775807 + 1");
    const auto caller = heap.newCompiledMethod(
        {}, std::array{string, objects.evaluateSelector}, sendUnaryAndReturn);
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(heap, caller));
    }, "SmallInteger addition overflow");
}

void returnsSmalltalkErrorsWithTheirOriginalMessage() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto message = heap.newString(objects.stringClass, "Anwendungsfehler");
    const auto error = heap.findSymbol("error:").value();
    const auto raise = heap.newCompiledMethod(
        {}, std::array{objects.objectClass, message, error}, sendOneAndReturn);
    heap.installMethod(heap.classOf(objects.objectClass), heap.internSymbol("failEvaluation"), raise);

    const auto source = heap.newString(objects.stringClass, "Object failEvaluation");
    const auto caller = heap.newCompiledMethod({}, std::array{source, objects.evaluateSelector}, sendUnaryAndReturn);
    const auto result = st80::executeMethod(heap, caller);
    if (heap.classOf(result) != heap.findClass("EvaluationError").value() || heap.fields(result).front() != message) {
        throw std::runtime_error("String evaluate must preserve the message passed to Smalltalk error:");
    }
}

void readsUnsignedStringBytes() {
    Heap heap;
    const auto integerClass = heap.newInstance({}, 0);
    constexpr std::array bytes{'\0', '\xff'};
    const auto receiver = heap.newString({}, std::string_view{bytes.data(), bytes.size()});

    for (std::size_t offset = 0; offset < bytes.size(); ++offset) {
        const auto index = heap.newSmallInteger(integerClass, static_cast<std::int64_t>(offset + 1));
        const auto result = st80::tryPrimitive(
            heap, &heap, st80::Primitive::stringByteAt, receiver, std::array{index});
        if (!result || heap.classOf(*result) != integerClass ||
            heap.smallIntegerValue(*result) != static_cast<unsigned char>(bytes[offset])) {
            throw std::runtime_error("String byteAt: must return an unsigned byte as a SmallInteger");
        }
    }
}

void readsCanonicalCharactersByStringAt() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = heap.lookupMethod(objects.stringClass, objects.stringAtSelector);
    if (!method || heap.primitiveNumber(*method) != 63) {
        throw std::runtime_error("String at: must use Blue Book primitive 63");
    }

    const std::string bytes{'\0', 'x', '\xff'};
    const auto string = heap.newString(objects.stringClass, bytes);
    const auto copy = heap.newString(objects.stringClass, bytes);
    const auto characterClass = heap.findClass("Character").value();
    for (std::size_t offset = 0; offset < bytes.size(); ++offset) {
        const auto code = static_cast<unsigned char>(bytes[offset]);
        const auto index = heap.newSmallInteger(objects.smallIntegerClass, static_cast<std::int64_t>(offset + 1));
        const auto character = heap.characterObject(code).value();
        if (heap.classOf(character) != characterClass || heap.smallIntegerValue(heap.fields(character).front()) != code) {
            throw std::runtime_error("Expected a Character containing the byte's code");
        }
        for (const auto receiver : {string, copy}) {
            const auto caller = heap.newCompiledMethod(
                {}, std::array{receiver, index, objects.stringAtSelector}, sendOneAndReturn);
            expectResult(heap, caller, character, "String at: must reuse the canonical Character across sends");
        }
    }
}

void fallsBackForInvalidStringAtIndex() {
    Heap heap;
    constexpr auto at = st80::Primitive::stringAt;
    const auto stringClass = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto string = heap.newString(stringClass, "x");
    const auto index = heap.newSmallInteger({}, 1);
    if (st80::tryPrimitive(heap, nullptr, at, string, std::array{index})) {
        throw std::runtime_error("String at: must decline when no Character table is installed");
    }

    const auto objects = st80::bootstrap(heap);
    constexpr std::array returnArgument{
        static_cast<std::byte>(st80::Opcode::pushTemporary), st80::test::returnTop,
    };
    const auto method = heap.newCompiledMethod({}, {}, returnArgument, std::to_underlying(at), 1);
    heap.installMethod(stringClass, selector, method);
    const std::array invalidIndices{
        heap.newSmallInteger(objects.smallIntegerClass, 0),
        heap.newSmallInteger(objects.smallIntegerClass, -1),
        heap.newSmallInteger(objects.smallIntegerClass, 2),
        heap.newSmallInteger(objects.smallIntegerClass, std::numeric_limits<std::int64_t>::max()),
        objects.nilObject,
    };
    for (const auto invalid : invalidIndices) {
        const auto caller = heap.newCompiledMethod({}, std::array{string, invalid, selector}, sendOneAndReturn);
        expectResult(heap, caller, invalid, "Failed String at: must pass its index to the fallback");
    }
}

void declinesStringByteAtForInvalidOperands() {
    Heap heap;
    const auto receiver = heap.newString({}, "42");
    const auto index = heap.newSmallInteger({}, 1);
    const auto ordinaryObject = heap.newInstance({}, 0);
    constexpr auto byteAt = st80::Primitive::stringByteAt;

    if (st80::tryPrimitive(heap, &heap, byteAt, receiver, {}) ||
        st80::tryPrimitive(heap, &heap, byteAt, receiver, std::array{index, index})) {
        throw std::runtime_error("String byteAt: must decline an incorrect argument count");
    }
    if (st80::tryPrimitive(heap, &heap, byteAt, ordinaryObject, std::array{index}) ||
        st80::tryPrimitive(heap, &heap, byteAt, st80::Oop{}, std::array{index})) {
        throw std::runtime_error("String byteAt: must decline a non-string receiver");
    }
    if (st80::tryPrimitive(heap, &heap, byteAt, receiver, std::array{ordinaryObject})) {
        throw std::runtime_error("String byteAt: must decline a non-integer index");
    }
}

void rejectsOutOfBoundsStringByteAt() {
    Heap heap;
    const auto receiver = heap.newString({}, "42");
    constexpr std::array indices{std::numeric_limits<std::int64_t>::min(), std::int64_t{0},
                                 std::int64_t{3}, std::numeric_limits<std::int64_t>::max()};

    for (const auto value : indices) {
        const auto index = heap.newSmallInteger({}, value);
        try {
            static_cast<void>(st80::tryPrimitive(
                heap, &heap, st80::Primitive::stringByteAt, receiver, std::array{index}));
        } catch (const std::out_of_range& error) {
            if (std::string_view{error.what()} == "String byteAt: index out of range") {
                continue;
            }
            throw;
        }
        throw std::runtime_error("String byteAt: accepted an out-of-range index");
    }
}

void rejectsStringByteAtOnReadOnlyHeap() {
    Heap heap;
    const auto receiver = heap.newString({}, "42");
    const auto index = heap.newSmallInteger({}, 1);

    try {
        static_cast<void>(st80::tryPrimitive(
            heap, nullptr, st80::Primitive::stringByteAt, receiver, std::array{index}));
    } catch (const std::runtime_error& error) {
        if (std::string_view{error.what()} == "String byteAt: requires a mutable heap") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected String byteAt: to require a mutable heap");
}

void writesBytesAndReturnsSmalltalkString() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto buffer = heap.newByteWriteBuffer(objects.byteWriteBufferClass, objects.stringClass);

    for (const auto value : {120, 121}) {
        const auto byte = heap.newSmallInteger(objects.smallIntegerClass, value);
        const auto write = heap.newCompiledMethod(
            {}, std::array{buffer, byte, objects.nextPutByteSelector}, sendOneAndReturn);
        if (st80::executeMethod(heap, write) != byte) {
            throw std::runtime_error("nextPutByte: must return the byte it wrote");
        }
    }

    const auto read = heap.newCompiledMethod(
        {}, std::array{buffer, objects.contentsSelector}, sendUnaryAndReturn);
    const auto result = st80::executeMethod(heap, read);
    if (heap.classOf(result) != objects.stringClass || heap.stringValue(result) != "xy") {
        throw std::runtime_error("Writing bytes 120 and 121 must produce the Smalltalk String xy");
    }
}

void allocatesFreshByteWriteBuffersBySend() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{objects.byteWriteBufferClass, objects.newSelector}, sendUnaryAndReturn);
    const auto first = st80::executeMethod(heap, caller);
    const auto second = st80::executeMethod(heap, caller);
    if (first == second || heap.classOf(first) != objects.byteWriteBufferClass ||
        heap.classOf(second) != objects.byteWriteBufferClass) {
        throw std::runtime_error("Each ByteWriteBuffer new send must create a distinct buffer of the requested class");
    }
    heap.appendByte(first, std::byte{0x33});
    const auto contents = heap.byteWriteBufferContents(second);
    if (heap.classOf(contents) != objects.stringClass || !heap.stringValue(contents).empty()) {
        throw std::runtime_error("A fresh ByteWriteBuffer must have empty contents of the bootstrap String class");
    }
}

void rejectsInvalidByteWriteBufferNewInvocation() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr auto newBuffer = st80::Primitive::byteWriteBufferNew;
    const auto unbound = heap.newCompiledMethod({}, {}, {}, std::to_underlying(newBuffer));
    if (st80::tryPrimitive(heap, &heap, newBuffer, objects.byteWriteBufferClass, std::array{objects.nilObject}) ||
        st80::tryPrimitive(heap, &heap, newBuffer, st80::Oop{}, {}) ||
        st80::tryPrimitive(heap, &heap, newBuffer, objects.nilObject, {}) ||
        st80::tryPrimitive(heap, &heap, newBuffer, objects.byteWriteBufferClass, {}) ||
        st80::tryPrimitive(heap, &heap, newBuffer, objects.byteWriteBufferClass, {}, nullptr, nullptr, unbound)) {
        throw std::runtime_error("ByteWriteBuffer new must decline extra arguments and missing class metadata");
    }

    const auto caller = heap.newCompiledMethod(
        {}, std::array{objects.byteWriteBufferClass, objects.newSelector}, sendUnaryAndReturn);
    expectPrimitiveError([&] {
        static_cast<void>(st80::executeMethod(std::as_const(heap), caller));
    }, "ByteWriteBuffer new requires a mutable heap");
}

void declinesByteWriteBufferPrimitivesForInvalidOperands() {
    Heap heap;
    const auto buffer = heap.newByteWriteBuffer({}, {});
    const auto integer = heap.newSmallInteger({}, 10);
    constexpr auto writeByte = st80::Primitive::byteWriteBufferNextPutByte;
    constexpr auto contents = st80::Primitive::byteWriteBufferContents;

    if (st80::tryPrimitive(heap, &heap, writeByte, buffer, {}) ||
        st80::tryPrimitive(heap, &heap, writeByte, integer, std::array{integer}) ||
        st80::tryPrimitive(heap, &heap, writeByte, buffer, std::array{buffer})) {
        throw std::runtime_error("nextPutByte: must decline invalid receivers and arguments");
    }
    if (st80::tryPrimitive(heap, &heap, contents, buffer, std::array{integer}) ||
        st80::tryPrimitive(heap, &heap, contents, st80::Oop{}, {})) {
        throw std::runtime_error("ByteWriteBuffer contents must decline invalid receivers and arguments");
    }
}

void rejectsOutOfRangeWriteBufferBytes() {
    Heap heap;
    const auto buffer = heap.newByteWriteBuffer({}, {});

    for (const auto value : {-1, 256}) {
        const auto argument = heap.newSmallInteger({}, value);
        expectPrimitiveError<std::out_of_range>([&] {
            static_cast<void>(st80::tryPrimitive(
                heap, &heap, st80::Primitive::byteWriteBufferNextPutByte, buffer, std::array{argument}));
        }, "nextPutByte: requires a byte from 0 to 255");
    }
    if (!heap.stringValue(heap.byteWriteBufferContents(buffer)).empty()) {
        throw std::runtime_error("Rejected writes must leave the buffer empty");
    }
}

void rejectsByteWriteBufferPrimitivesOnReadOnlyHeap() {
    Heap heap;
    const auto buffer = heap.newByteWriteBuffer({}, {});
    const auto byte = heap.newSmallInteger({}, 10);
    expectPrimitiveError([&] {
        static_cast<void>(st80::tryPrimitive(
            heap, nullptr, st80::Primitive::byteWriteBufferNextPutByte, buffer, std::array{byte}));
    }, "nextPutByte: requires a mutable heap");
    expectPrimitiveError([&] {
        static_cast<void>(st80::tryPrimitive(
            heap, nullptr, st80::Primitive::byteWriteBufferContents, buffer, {}));
    }, "ByteWriteBuffer contents requires a mutable heap");
}

void declinesInvalidCompiledMethodAndClassQueries() {
    using st80::Primitive;
    st80::Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto zero = heap.newSmallIntegerFromSize(0);
    const auto two = heap.newSmallIntegerFromSize(2);
    const auto method = heap.newCompiledMethod({}, std::array{objects.nilObject}, std::array{std::byte{0x7B}});
    const auto reject = [&](Primitive primitive, st80::Oop receiver,
                            std::initializer_list<st80::Oop> arguments, bool mutableHeap = true) {
        if (st80::tryPrimitive(heap, mutableHeap ? &heap : nullptr, primitive, receiver, arguments)) {
            throw std::runtime_error("Invalid reflective invocation must fall back");
        }
    };
    reject(Primitive::objectError, objects.nilObject, {});
    reject(Primitive::objectError, objects.nilObject, {zero});
    reject(Primitive::behaviorCanUnderstand, objects.objectClass, {});
    reject(Primitive::behaviorCanUnderstand, objects.nilObject, {objects.classSelector});
    reject(Primitive::behaviorInstSize, objects.objectClass, {zero});
    reject(Primitive::behaviorInstSize, objects.objectClass, {}, false);
    reject(Primitive::behaviorInstSize, objects.nilObject, {});
    reject(Primitive::metaclassSoleInstance, objects.classClass, {zero});
    reject(Primitive::metaclassSoleInstance, objects.nilObject, {});
    reject(Primitive::metaclassSoleInstance, objects.classClass, {});
    reject(Primitive::compiledMethodNumLiterals, method, {zero});
    reject(Primitive::compiledMethodNumLiterals, method, {}, false);
    reject(Primitive::compiledMethodPrimitive, objects.nilObject, {});
    reject(Primitive::compiledMethodLiteralAt, method, {});
    reject(Primitive::compiledMethodLiteralAt, objects.nilObject, {two});
    reject(Primitive::compiledMethodLiteralAt, method, {zero});
    reject(Primitive::compiledMethodLiteralAt, method, {two});
    reject(Primitive::compiledMethodBytecodeAt, method, {two});
    reject(Primitive::compiledMethodBytecodeAt, method, {heap.newSmallIntegerFromSize(1)}, false);
}

void returnsNilForMetaclassesWithoutASoleInstance() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto metaclassClass = heap.findClass("Metaclass").value();
    const auto withoutSuffix = heap.newClass("DetachedMetaclass", metaclassClass);
    const auto withoutOwner = heap.newClass("MissingOwner class", metaclassClass);
    const auto soleInstance = [&](st80::Oop receiver) {
        return st80::tryPrimitive(heap, nullptr, st80::Primitive::metaclassSoleInstance, receiver, {});
    };

    if (soleInstance(withoutSuffix) != objects.nilObject || soleInstance(withoutOwner) != objects.nilObject) {
        throw std::runtime_error("An orphan metaclass must return the bootstrap nil instead of requesting fallback");
    }
    if (soleInstance(heap.classOf(objects.smallIntegerClass)) != objects.smallIntegerClass) {
        throw std::runtime_error("A metaclass with an owner must return its sole instance");
    }
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"returnsClassFromPrimitive", returnsClassFromPrimitive},
        TestCase{"declinesInvalidCompiledMethodAndClassQueries", declinesInvalidCompiledMethodAndClassQueries},
        TestCase{"returnsNilForMetaclassesWithoutASoleInstance", returnsNilForMetaclassesWithoutASoleInstance},
        TestCase{"rejectsInvalidClassReflectionInvocations", rejectsInvalidClassReflectionInvocations},
        TestCase{"internsOrdinaryClassNamesAsSymbols", internsOrdinaryClassNamesAsSymbols},
        TestCase{"readsPointerFieldsByOneBasedIndex", readsPointerFieldsByOneBasedIndex},
        TestCase{"declinesUnsupportedInstanceVariableReads", declinesUnsupportedInstanceVariableReads},
        TestCase{"comparesObjectIdentityOnReadOnlyHeap", comparesObjectIdentityOnReadOnlyHeap},
        TestCase{"comparesSmallIntegerIdentityByValue", comparesSmallIntegerIdentityByValue},
        TestCase{"declinesObjectIdentityWithoutBooleansOrWithWrongArity",
                 declinesObjectIdentityWithoutBooleansOrWithWrongArity},
        TestCase{"rejectsSmallIntegerAdditionOverflow", rejectsSmallIntegerAdditionOverflow},
        TestCase{"declinesSmallIntegerAdditionForInvalidOperands",
                 declinesSmallIntegerAdditionForInvalidOperands},
        TestCase{"rejectsSmallIntegerAdditionOnReadOnlyHeap", rejectsSmallIntegerAdditionOnReadOnlyHeap},
        TestCase{"acceptsSmallIntegerAdditionAtBothBounds", acceptsSmallIntegerAdditionAtBothBounds},
        TestCase{"validatesSmallIntegerSubtractionBounds", validatesSmallIntegerSubtractionBounds},
        TestCase{"validatesSmallIntegerMultiplication", validatesSmallIntegerMultiplication},
        TestCase{"declinesSmallIntegerEqualityForInvalidOperands",
                 declinesSmallIntegerEqualityForInvalidOperands},
        TestCase{"dividesSmallIntegersRoundingDown", dividesSmallIntegersRoundingDown},
        TestCase{"validatesSmallIntegerDivision", validatesSmallIntegerDivision},
        TestCase{"dividesSmallIntegersRoundingTowardZero", dividesSmallIntegersRoundingTowardZero},
        TestCase{"fallsBackWhenSmallIntegerQuotientCannotBeRepresented", fallsBackWhenSmallIntegerQuotientCannotBeRepresented},
        TestCase{"readsBytesAndReturnsNilAtEndOfInput", readsBytesAndReturnsNilAtEndOfInput},
        TestCase{"detectsEndOfInputByNilIdentity", detectsEndOfInputByNilIdentity},
        TestCase{"detectsLineFeedBySmallIntegerEquality", detectsLineFeedBySmallIntegerEquality},
        TestCase{"rejectsNextByteOnFailedInput", rejectsNextByteOnFailedInput},
        TestCase{"rejectsInvalidNextByteInvocation", rejectsInvalidNextByteInvocation},
        TestCase{"writesBytesToStandardOutput", writesBytesToStandardOutput},
        TestCase{"rejectsInvalidTerminalWriteOperands", rejectsInvalidTerminalWriteOperands},
        TestCase{"rejectsUnavailableTerminalOutput", rejectsUnavailableTerminalOutput},
        TestCase{"returnsStringSizeAsSmallInteger", returnsStringSizeAsSmallInteger},
        TestCase{"rejectsInvalidStringSizeInvocation", rejectsInvalidStringSizeInvocation},
        TestCase{"evaluatesBootstrapExpressionsFromStrings", evaluatesBootstrapExpressionsFromStrings},
        TestCase{"rejectsInvalidBootstrapEvaluateInvocation", rejectsInvalidBootstrapEvaluateInvocation},
        TestCase{"compilesMethodsInTheReceivingClass", compilesMethodsInTheReceivingClass},
        TestCase{"rejectsInvalidBootstrapCompileInvocations", rejectsInvalidBootstrapCompileInvocations},
        TestCase{"definesSubclassesWithInheritedFieldsAndMetaclasses", definesSubclassesWithInheritedFieldsAndMetaclasses},
        TestCase{"rejectsClassDefinitionsWithoutChangingBindings", rejectsClassDefinitionsWithoutChangingBindings},
        TestCase{"declinesInvalidBootstrapSubclassInvocations", declinesInvalidBootstrapSubclassInvocations},
        TestCase{"declinesSubclassDefinitionBeforeBootstrap", declinesSubclassDefinitionBeforeBootstrap},
        TestCase{"returnsInvalidExpressionForRejectedSource", returnsInvalidExpressionForRejectedSource},
        TestCase{"propagatesBootstrapEvaluationRuntimeErrors", propagatesBootstrapEvaluationRuntimeErrors},
        TestCase{"returnsSmalltalkErrorsWithTheirOriginalMessage", returnsSmalltalkErrorsWithTheirOriginalMessage},
        TestCase{"readsUnsignedStringBytes", readsUnsignedStringBytes},
        TestCase{"readsCanonicalCharactersByStringAt", readsCanonicalCharactersByStringAt},
        TestCase{"fallsBackForInvalidStringAtIndex", fallsBackForInvalidStringAtIndex},
        TestCase{"declinesStringByteAtForInvalidOperands", declinesStringByteAtForInvalidOperands},
        TestCase{"rejectsOutOfBoundsStringByteAt", rejectsOutOfBoundsStringByteAt},
        TestCase{"rejectsStringByteAtOnReadOnlyHeap", rejectsStringByteAtOnReadOnlyHeap},
        TestCase{"writesBytesAndReturnsSmalltalkString", writesBytesAndReturnsSmalltalkString},
        TestCase{"allocatesFreshByteWriteBuffersBySend", allocatesFreshByteWriteBuffersBySend},
        TestCase{"rejectsInvalidByteWriteBufferNewInvocation", rejectsInvalidByteWriteBufferNewInvocation},
        TestCase{"declinesByteWriteBufferPrimitivesForInvalidOperands",
                 declinesByteWriteBufferPrimitivesForInvalidOperands},
        TestCase{"rejectsOutOfRangeWriteBufferBytes", rejectsOutOfRangeWriteBufferBytes},
        TestCase{"rejectsByteWriteBufferPrimitivesOnReadOnlyHeap", rejectsByteWriteBufferPrimitivesOnReadOnlyHeap},
    };
    return st80::test::runTests(argc, argv, cases);
}
