#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "primitives.hpp"
#include "test_runner.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

struct Kernel {
    st80::Heap heap;
    st80::BootstrapObjects objects = st80::bootstrap(heap);

    st80::Oop evaluate(std::string_view source) {
        return st80::executeMethod(heap, st80::compileBootstrapExpression(heap, objects, source));
    }

    void expectInteger(std::string_view source, std::int64_t expected) {
        const auto result = evaluate(source);
        if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != expected) {
            throw std::runtime_error("Unexpected integer for " + std::string{source});
        }
    }

    void expectBoolean(std::string_view source, bool expected) {
        if (evaluate(source) != (expected ? objects.trueObject : objects.falseObject)) {
            throw std::runtime_error("Unexpected Boolean for " + std::string{source});
        }
    }

    void expectString(std::string_view source, std::string_view expected) {
        if (heap.stringValue(evaluate(source)) != expected) {
            throw std::runtime_error("Unexpected String for " + std::string{source});
        }
    }

    void expectError(std::string_view source, std::string_view expected) {
        try {
            static_cast<void>(evaluate(source));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == expected) {
                return;
            }
            throw;
        }
        throw std::runtime_error("Expected an error for " + std::string{source});
    }
};

void computesMagnitudeAndIntegerProtocolInSmalltalk() {
    Kernel kernel;
    kernel.expectInteger("2 min: 5", 2);
    kernel.expectInteger("5 min: 2", 2);
    kernel.expectInteger("2 max: 5", 5);
    kernel.expectInteger("5 max: 2", 5);
    kernel.expectBoolean("1 between: 2 and: 5", false);
    kernel.expectBoolean("2 between: 2 and: 5", true);
    kernel.expectBoolean("5 between: 2 and: 5", true);
    kernel.expectBoolean("6 between: 2 and: 5", false);
    kernel.expectInteger("-9 abs", 9);
    kernel.expectInteger("9 abs", 9);
    kernel.expectInteger("9 squared", 81);
    kernel.expectInteger("-9 sign", -1);
    kernel.expectInteger("0 sign", 0);
    kernel.expectInteger("9 sign", 1);
    kernel.expectBoolean("-9 negative", true);
    kernel.expectBoolean("0 positive", true);
    kernel.expectBoolean("0 strictlyPositive", false);
    kernel.expectBoolean("9 strictlyPositive", true);
    kernel.expectInteger("SmallInteger minVal", std::numeric_limits<std::int64_t>::min());
    kernel.expectInteger("SmallInteger maxVal", std::numeric_limits<std::int64_t>::max());
    kernel.expectBoolean("-3 odd", true);
    kernel.expectBoolean("-4 even", true);
    kernel.expectBoolean("(1 / 2) isInteger", false);
    kernel.expectBoolean("1 isInteger", true);
    kernel.expectInteger("1 generality", 20);
    kernel.expectInteger("1 coerce: (-7 / 3)", -2);
    kernel.expectInteger("0 factorial", 1);
    kernel.expectInteger("5 factorial", 120);
    kernel.expectInteger("-54 gcd: 24", 6);
    kernel.expectInteger("-54 lcm: 24", 216);
    kernel.expectInteger("0 lcm: 24", 0);
    kernel.expectInteger("24 lcm: 0", 0);
    kernel.expectInteger("-9223372036854775808 gcd: 2", 2);
    kernel.expectInteger("-9223372036854775808 rem: -1", 0);
    kernel.expectInteger("-7 rem: 3", -1);
    kernel.expectInteger("2 raisedToInteger: 10", 1024);
    kernel.expectInteger("0 raisedToInteger: 0", 1);
    kernel.expectInteger("-1 raisedToInteger: -9223372036854775808", 1);
    kernel.expectString("(2 raisedToInteger: -3) printString", "(1/8)");
    kernel.expectError("-1 factorial", "factorial requires a nonnegative integer");
    kernel.expectError("1 / 0", "zero denominator");
    kernel.expectError("1 quo: 0", "invalid or out-of-range SmallInteger quotient");
    kernel.expectError("1 + nil", "unsupported integer arithmetic operands");
}

void computesAndComparesReducedFractions() {
    Kernel kernel;
    const auto fraction = kernel.evaluate("Fraction numerator: 6 denominator: -4");
    if (kernel.heap.classOf(fraction) != kernel.heap.findClass("Fraction").value()) {
        throw std::runtime_error("The explicit Fraction factory must create a Fraction");
    }
    kernel.expectInteger("(Fraction numerator: 6 denominator: -4) numerator", -6);
    kernel.expectInteger("(Fraction numerator: 6 denominator: -4) denominator", 4);
    kernel.expectInteger("(4 asFraction) numerator", 4);
    kernel.expectInteger("(4 asFraction) denominator", 1);
    kernel.expectInteger("(1 / 2) generality", 60);
    kernel.expectInteger("((1 / 2) coerce: 4) numerator", 4);
    kernel.expectInteger("6 / -3", -2);
    kernel.expectInteger("-9223372036854775808 / -9223372036854775808", 1);
    kernel.expectString("(6 / -4) printString", "(-3/2)");
    kernel.expectString("((1 / 3) + (1 / 6)) printString", "(1/2)");
    kernel.expectString("(2 + (1 / 2)) printString", "(5/2)");
    kernel.expectString("(2 - (1 / 2)) printString", "(3/2)");
    kernel.expectInteger("2 * (1 / 2)", 1);
    kernel.expectInteger("(1 / 2) / (1 / 4)", 2);
    kernel.expectInteger("(1 / 2) / (-1 / 4)", -2);
    kernel.expectInteger("(SmallInteger minVal asFraction) - SmallInteger minVal", 0);
    kernel.expectInteger("(SmallInteger minVal asFraction) / 1", std::numeric_limits<std::int64_t>::min());
    kernel.expectInteger("(Fraction numerator: 6 denominator: 3) reduced", 2);
    kernel.expectInteger("2 // (3 / 2)", 1);
    kernel.expectInteger("-2 quo: (3 / 2)", -1);
    kernel.expectInteger("-2 \\\\ (3 / 2)", 1);
    kernel.expectString("((3 / 2) reciprocal) printString", "(2/3)");
    kernel.expectBoolean("(Fraction numerator: 2 denominator: 4) = (1 / 2)", true);
    kernel.expectBoolean("(3 / 5) = (3 / 4)", false);
    kernel.expectBoolean("(3 / 5) = nil", false);
    kernel.expectBoolean("(3 / 5) = (2 / 5)", false);
    kernel.expectBoolean("(2 asFraction) = 2", true);
    kernel.expectBoolean("2 = (2 asFraction)", true);
    kernel.expectBoolean("(1 / 2) < (2 / 3)", true);
    kernel.expectBoolean("(2 / 3) < (1 / 2)", false);
    kernel.expectBoolean("0 < (1 / 2)", true);
    kernel.expectBoolean("0 > (1 / 2)", false);
    kernel.expectBoolean("(1 / 2) < (2 / 4)", false);
    kernel.expectBoolean("(9223372036854775806 / 9223372036854775807) < (9223372036854775805 / 9223372036854775806)", false);
    kernel.expectInteger("(2 asFraction) hash", 2);
    kernel.expectBoolean("(Fraction numerator: 2 denominator: 4) hash = (1 / 2) hash", true);
    kernel.expectError("Fraction numerator: 2 denominator: 0", "zero denominator");
    kernel.expectError("Fraction numerator: (1 / 2) denominator: 3", "fraction numerator must be a SmallInteger");
    kernel.expectError("Fraction numerator: 1 denominator: (1 / 2)", "fraction denominator must be a SmallInteger");
    kernel.expectError("(1 / 2) / 0", "zero denominator");
}

void truncatesAndRoundsFractions() {
    Kernel kernel;
    kernel.expectInteger("(-7 / 3) asInteger", -2);
    kernel.expectInteger("(-7 / 3) floor", -3);
    kernel.expectInteger("(7 / 3) floor", 2);
    kernel.expectInteger("(-7 / 3) ceiling", -2);
    kernel.expectInteger("(7 / 3) ceiling", 3);
    kernel.expectInteger("(-3 / 2) rounded", -2);
    kernel.expectInteger("(3 / 2) rounded", 2);
    kernel.expectInteger("(4 / 3) rounded", 1);
    kernel.expectInteger("(5 / 3) rounded", 2);
    kernel.expectInteger("(9223372036854775807 / 3) rounded", 3074457345618258602);
    kernel.expectInteger("-7 truncateTo: 3", -6);
    kernel.expectInteger("-7 roundTo: 3", -6);
    kernel.expectInteger("-9223372036854775808 floor", std::numeric_limits<std::int64_t>::min());
    kernel.expectInteger("9223372036854775807 ceiling", std::numeric_limits<std::int64_t>::max());
    kernel.expectInteger("9223372036854775807 rounded", std::numeric_limits<std::int64_t>::max());
}

void bindsAndChecksBlueBookBitPrimitives() {
    Kernel kernel;
    constexpr std::array bindings{
        std::pair{"bitAnd:", st80::Primitive::smallIntegerBitAnd},
        std::pair{"bitOr:", st80::Primitive::smallIntegerBitOr},
        std::pair{"bitXor:", st80::Primitive::smallIntegerBitXor},
        std::pair{"bitShift:", st80::Primitive::smallIntegerBitShift},
    };
    auto& heap = kernel.heap;
    const auto& objects = kernel.objects;
    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, 1);
    for (const auto& [selector, primitive] : bindings) {
        const auto method = heap.lookupMethod(objects.smallIntegerClass, heap.findSymbol(selector).value()).value();
        if (heap.primitiveNumber(method) != std::to_underlying(primitive) ||
            st80::tryPrimitive(heap, &heap, primitive, integer, {}) ||
            st80::tryPrimitive(heap, &heap, primitive, objects.nilObject, std::array{integer}) ||
            st80::tryPrimitive(heap, &heap, primitive, integer, std::array{objects.nilObject})) {
            throw std::runtime_error("Invalid primitive binding or operands for " + std::string{selector});
        }
    }

    kernel.expectInteger("6 bitAnd: 3", 2);
    kernel.expectInteger("6 bitOr: 3", 7);
    kernel.expectInteger("6 bitXor: 3", 5);
    kernel.expectInteger("6 bitShift: 2", 24);
    kernel.expectInteger("-5 bitShift: -1", -3);
    kernel.expectInteger("-5 bitShift: -9223372036854775808", -1);
    kernel.expectInteger("0 bitShift: 9223372036854775807", 0);
    kernel.expectInteger("-1 bitShift: 63", std::numeric_limits<std::int64_t>::min());
    kernel.expectInteger("-9223372036854775808 bitShift: 0", std::numeric_limits<std::int64_t>::min());
    kernel.expectInteger("-9223372036854775808 bitInvert", std::numeric_limits<std::int64_t>::max());
    kernel.expectBoolean("7 allMask: 3", true);
    kernel.expectBoolean("4 anyMask: 3", false);
    kernel.expectBoolean("7 anyMask: 3", true);
    kernel.expectBoolean("4 noMask: 3", true);
    kernel.expectInteger("0 highBit", 0);
    kernel.expectInteger("SmallInteger maxVal highBit", 63);
    kernel.expectInteger("6 bitAt: 1", 0);
    kernel.expectInteger("6 bitAt: 2", 1);
    kernel.expectInteger("-2 bitAt: 65", 1);
    kernel.expectError("-1 highBit", "highBit requires a nonnegative integer");
    kernel.expectError("42 bitAt: 0", "bit index must be positive");
    kernel.expectString("0 printStringRadix: 36", "0");
    kernel.expectString("35 printStringRadix: 36", "Z");
    kernel.expectString("43690 printStringRadix: 16", "AAAA");
    kernel.expectString("-43690 printStringRadix: 16", "-AAAA");
    kernel.expectString("SmallInteger minVal printStringRadix: 16", "-8000000000000000");
    kernel.expectError("42 printStringRadix: 1", "print base must be between 2 and 36");
    for (const auto [value, offset] : {std::pair{1, 63}, std::pair{-2, 63}, std::pair{1, 64}}) {
        const auto receiver = heap.newSmallInteger(objects.smallIntegerClass, value);
        const auto shift = heap.newSmallInteger(objects.smallIntegerClass, offset);
        if (st80::tryPrimitive(heap, &heap, st80::Primitive::smallIntegerBitShift, receiver, std::array{shift})) {
            throw std::runtime_error("Out-of-range shift must fail its primitive");
        }
    }
    try {
        static_cast<void>(st80::tryPrimitive(heap, nullptr, st80::Primitive::smallIntegerBitAnd,
                                             integer, std::array{integer}));
    } catch (const std::runtime_error& error) {
        if (std::string_view{error.what()} == "SmallInteger bit operation requires a mutable heap") {
            return;
        }
        throw;
    }
    throw std::runtime_error("A bit primitive must require a mutable heap");
}

void characterFactoriesReturnCanonicalCharacters() {
    Kernel kernel;
    auto& heap = kernel.heap;
    const auto& objects = kernel.objects;
    const auto klass = heap.findClass("Character").value();
    const auto code = heap.newSmallInteger(objects.smallIntegerClass, 65);
    const auto below = heap.newSmallInteger(objects.smallIntegerClass, -1);
    const auto above = heap.newSmallInteger(objects.smallIntegerClass, 256);
    constexpr auto primitive = st80::Primitive::characterValue;
    if (st80::tryPrimitive(heap, nullptr, primitive, klass, std::array{code}) != heap.characterObject(65) ||
        st80::tryPrimitive(heap, nullptr, primitive, klass, {}) ||
        st80::tryPrimitive(heap, nullptr, primitive, objects.nilObject, std::array{code}) ||
        st80::tryPrimitive(heap, nullptr, primitive, klass, std::array{objects.nilObject}) ||
        st80::tryPrimitive(heap, nullptr, primitive, klass, std::array{below}) ||
        st80::tryPrimitive(heap, nullptr, primitive, klass, std::array{above})) {
        throw std::runtime_error("Character lookup must reuse bootstrap identities and validate its arguments");
    }
    kernel.expectBoolean("(Character value: 65) == 65 asCharacter", true);
    kernel.expectBoolean("(Character value: 65) deepCopy == 65 asCharacter", true);
    kernel.expectBoolean("(Character value: 65) shallowCopy == 65 asCharacter", true);
    kernel.expectString("(Character value: 65) printString", "$A");
    kernel.expectInteger("(Character value: 0) asInteger", 0);
    kernel.expectInteger("(Character value: 255) asInteger", 255);
    kernel.expectInteger("Character backspace asciiValue", 8);
    kernel.expectInteger("Character esc asciiValue", 27);
    kernel.expectInteger("(Character digitValue: 9) digitValue", 9);
    kernel.expectInteger("(Character digitValue: 35) digitValue", 35);
    kernel.expectInteger("(Character value: 97) digitValue", -1);
    kernel.expectBoolean("(Character value: 97) asUppercase == 65 asCharacter", true);
    kernel.expectBoolean("(Character value: 65) asLowercase == 97 asCharacter", true);
    kernel.expectBoolean("(Character value: 97) asLowercase == 97 asCharacter", true);
    kernel.expectBoolean("(Character value: 65) asUppercase == 65 asCharacter", true);
    kernel.expectBoolean("(Character value: 65) < 97 asCharacter", true);
    kernel.expectBoolean("(Character value: 97) isLetter", true);
    kernel.expectBoolean("(Character value: 49) isAlphaNumeric", true);
    kernel.expectBoolean("(Character value: 1) isAlphaNumeric", false);
    kernel.expectBoolean("Character space isSeparator", true);
    kernel.expectBoolean("Character cr isSeparator", true);
    kernel.expectBoolean("Character tab isSeparator", true);
    kernel.expectBoolean("Character newPage isSeparator", true);
    kernel.expectBoolean("10 asCharacter isSeparator", true);
    kernel.expectBoolean("65 asCharacter isSeparator", false);
    kernel.expectError("Character digitValue: 36", "digit value must be from 0 to 35");
    kernel.expectError("Character value: -1", "character value must be an integer from 0 to 255");
}

void representsTimesAsSmalltalkValues() {
    Kernel kernel;
    kernel.expectInteger("(Time fromSeconds: 0) asSeconds", 0);
    kernel.expectInteger("(Time fromSeconds: -1) asSeconds", -1);
    kernel.expectInteger("(Time fromSeconds: SmallInteger minVal) asSeconds", std::numeric_limits<std::int64_t>::min());
    kernel.expectInteger("(Time fromSeconds: SmallInteger maxVal) asSeconds", std::numeric_limits<std::int64_t>::max());
    kernel.expectInteger("(Time fromSeconds: 45296) hours", 12);
    kernel.expectInteger("(Time fromSeconds: 45296) minutes", 34);
    kernel.expectInteger("(Time fromSeconds: 45296) seconds", 56);
    kernel.expectString("(Time fromSeconds: 45296) printString", "12:34:56 pm");
    kernel.expectString("(Time fromSeconds: 46861) printString", "1:01:01 pm");
    kernel.expectString("(Time fromSeconds: 0) printString", "12:00:00 am");
    kernel.expectString("(Time fromSeconds: 3600) printString", "1:00:00 am");
    kernel.expectInteger("((Time fromSeconds: 30) addTime: (Time fromSeconds: 40)) asSeconds", 70);
    kernel.expectInteger("((Time fromSeconds: 30) subtractTime: (Time fromSeconds: 40)) asSeconds", -10);
    kernel.expectBoolean("(Time fromSeconds: 30) < (Time fromSeconds: 40)", true);
    kernel.expectBoolean("(Time fromSeconds: 30) = (Time fromSeconds: 30)", true);
    kernel.expectBoolean("(Time fromSeconds: 30) = nil", false);
    kernel.expectInteger("(Time fromSeconds: 30) hash", 30);
}

void representsGregorianDatesAsSmalltalkValues() {
    Kernel kernel;
    kernel.expectInteger("Date leapYear: 1900", 0);
    kernel.expectInteger("Date leapYear: 1901", 0);
    kernel.expectInteger("Date leapYear: 1904", 1);
    kernel.expectInteger("Date leapYear: 2000", 1);
    kernel.expectInteger("Date leapYear: 2100", 0);
    kernel.expectInteger("(Date fromDays: 1) asSeconds", 86400);
    kernel.expectInteger("(Date fromDays: -1) asSeconds", -86400);
    kernel.expectInteger("(Date fromDays: 146097) year", 2301);
    kernel.expectInteger("(Date newDay: 366 year: 1901) year", 1902);
    kernel.expectInteger("(Date newDay: 0 year: 1901) day", 365);
    kernel.expectString("(Date fromDays: 0) printString", "1 January 1901");
    kernel.expectBoolean("(Date fromDays: 0) weekday == #Tuesday", true);
    kernel.expectBoolean("(Date fromDays: 5) weekday == #Sunday", true);
    kernel.expectBoolean("(Date fromDays: 0) = (Date newDay: 1 year: 1901)", true);
    kernel.expectBoolean("(Date fromDays: 0) = (Date newDay: 2 year: 1901)", false);
    kernel.expectBoolean("(Date fromDays: 0) = (Date newDay: 1 year: 1902)", false);
    kernel.expectBoolean("(Date fromDays: 0) = nil", false);
    kernel.expectBoolean("(Date fromDays: 0) < (Date newDay: 2 year: 1901)", true);
    kernel.expectBoolean("(Date fromDays: 0) < (Date newDay: 1 year: 1902)", true);
    kernel.expectBoolean("(Date fromDays: 0) hash = (Date newDay: 1 year: 1901) hash", true);
    kernel.expectString("((Date newDay: 28 month: #Feb year: 2000) addDays: 1) printString", "29 February 2000");
    kernel.expectString("((Date newDay: 1 month: #March year: 2000) subtractDays: 1) printString", "29 February 2000");
    kernel.expectString("((Date newDay: 1 month: #March year: 2100) subtractDays: 1) printString", "28 February 2100");
    kernel.expectString("((Date fromDays: 0) previous: #Sunday) printString", "30 December 1900");
    kernel.expectInteger("(Date newDay: 29 month: 'fEb' year: 2000) dayOfMonth", 29);
    kernel.expectInteger("(Date newDay: 28 month: 'feb' year: 99) year", 1999);
    kernel.expectInteger("(Date newDay: 29 month: #February year: 2000) leap", 1);
    kernel.expectInteger("(Date newDay: 29 month: #February year: 2000) daysInMonth", 29);
    kernel.expectInteger("(Date newDay: 29 month: #February year: 2000) daysLeftInYear", 306);
    kernel.expectInteger("Date daysInMonth: #August forYear: 2020", 31);
    kernel.expectInteger("Date dayOfWeek: #Saturday", 6);
    kernel.expectInteger("(Date fromDays: 5) subtractDate: (Date fromDays: -5)", 10);
    kernel.expectError("Date newDay: 29 month: #February year: 2100", "invalid day of month");
    kernel.expectError("Date indexOfMonth: ''", "unrecognized month name");
    kernel.expectError("Date indexOfMonth: 'Extraordinarily long month name'", "unrecognized month name");
    kernel.expectError("Date dayOfWeek: 'Funday'", "unrecognized weekday name");
    kernel.expectError("Date nameOfDay: 8", "invalid weekday index");
    kernel.expectError("Date nameOfMonth: 13", "invalid month index");
}

void readsBlueBookClockWords() {
    Kernel kernel;
    auto& heap = kernel.heap;
    const auto timeClass = heap.findClass("Time").value();
    const auto buffer = kernel.evaluate("ByteArray new: 5");
    const auto shortBuffer = kernel.evaluate("ByteArray new: 3");
    const auto wordBuffer = kernel.evaluate("Bitmap new: 5");
    const auto pointerBuffer = kernel.evaluate("Array new: 5");
    const auto symbol = heap.internSymbol("clock");

    constexpr auto rawSeconds = [] {
        using namespace std::chrono;
        const auto start = sys_days{1901y / January / 1};
        return static_cast<std::uint32_t>(duration_cast<seconds>(system_clock::now() - start).count());
    };
    const auto wordAt = [&](st80::Oop object, bool littleEndian) {
        std::uint32_t word = 0;
        for (std::size_t index = 0; index < 4; ++index) {
            const auto part = std::get<std::uint16_t>(*heap.storageAt(object, index, false));
            const auto shift = (littleEndian ? index : 3 - index) * 8;
            word |= static_cast<std::uint32_t>(part) << shift;
        }
        return word;
    };

    constexpr auto secondsClock = st80::Primitive::secondsClock;
    const auto before = rawSeconds();
    const auto result = st80::tryPrimitive(heap, &heap, secondsClock, timeClass, std::array{buffer});
    const auto word = wordAt(buffer, true);
    const auto bigEndianWord = wordAt(kernel.evaluate("Time timeWords"), false);
    const auto after = rawSeconds();
    if (result != timeClass || word - before > after - before || bigEndianWord - before > after - before ||
        heap.storageAt(buffer, 4, false) != st80::Heap::StorageValue{std::uint16_t{0}}) {
        throw std::runtime_error("Time clock words must encode the epoch counter without writing past four bytes");
    }

    for (const auto invalid : {shortBuffer, wordBuffer, pointerBuffer, symbol, st80::Oop{}}) {
        if (st80::tryPrimitive(heap, &heap, secondsClock, timeClass, std::array{invalid})) {
            throw std::runtime_error("The clock requires a mutable byte-indexed receiver argument");
        }
    }
    if (st80::tryPrimitive(heap, &heap, secondsClock, timeClass, {}) ||
        st80::tryPrimitive(heap, nullptr, secondsClock, timeClass, std::array{buffer})) {
        throw std::runtime_error("The clock requires the right arity and a mutable VM heap");
    }

    constexpr auto localOffset = st80::Primitive::localClockOffset;
    const auto invalidInstant = kernel.evaluate("-1");
    if (st80::tryPrimitive(heap, &heap, localOffset, timeClass, {}) ||
        st80::tryPrimitive(heap, &heap, localOffset, timeClass, std::array{symbol}) ||
        st80::tryPrimitive(heap, &heap, localOffset, timeClass, std::array{invalidInstant}) ||
        st80::tryPrimitive(heap, nullptr, localOffset, timeClass, std::array{invalidInstant})) {
        throw std::runtime_error("The host time-zone lookup must validate its epoch argument");
    }
    kernel.expectError("Time secondClockInto: (ByteArray new: 3)",
                       "secondClockInto: requires at least four writable bytes");
    kernel.expectError("Time millisecondClockInto: (ByteArray new: 3)",
                       "millisecondClockInto: requires at least four writable bytes");
    kernel.expectError("Time localClockOffsetAt: -1", "host time zone is unavailable for this date");
    kernel.expectBoolean("Time millisecondClockValue between: 0 and: 4294967295", true);
    kernel.expectBoolean("Date today class = Date", true);
    kernel.expectBoolean("Time now class = Time", true);
    kernel.expectBoolean("Date dateAndTimeNow size = 2", true);
}

void generatesTheHistoricalRandomSequenceFromASeed() {
    Kernel kernel;
    const auto randomClass = kernel.heap.findClass("Random").value();
    const auto generator = kernel.evaluate("Random seed: 0");
    const auto next = kernel.heap.findSymbol("next").value();
    constexpr std::array callerBytes{std::byte{0x20}, std::byte{0xD1}, std::byte{0x7C}};
    const auto caller = kernel.heap.newCompiledMethod({}, std::array{generator, next}, callerBytes);
    for (const auto& [numerator, denominator] : {std::pair{13849, 65536}, std::pair{2367, 32768},
                                                 std::pair{41535, 65536}}) {
        const auto fraction = st80::executeMethod(kernel.heap, caller);
        const auto fields = kernel.heap.fields(fraction);
        if (kernel.heap.smallIntegerValue(fields[0]) != numerator ||
            kernel.heap.smallIntegerValue(fields[1]) != denominator) {
            throw std::runtime_error("The generator must update and retain its seed");
        }
    }
    kernel.expectBoolean("(Random seed: 65536) next = (13849 / 65536)", true);
    kernel.expectBoolean("(Random seed: 46307) next = (13849 / 65536)", true);
    kernel.expectBoolean("(Random seed: 0) atEnd", false);
    kernel.expectBoolean("Random new next between: 0 and: 1", true);
    if (kernel.heap.classOf(generator) != randomClass) {
        throw std::runtime_error("The seeded generator must be a Random instance");
    }
    kernel.expectError("(Random seed: 0) nextPut: 1", "Random is read-only");
}

void computesWithLargeIntegerDigitStorage() {
    Kernel kernel;
    for (const auto source : {
             "LargePositiveInteger class>>testWideValue | number | "
             "number := self new: 10. number digitAt: 9 put: 1. ^number",
             "LargePositiveInteger class>>testBoxedValue | number | "
             "number := self new: 3. number digitAt: 1 put: 255. number digitAt: 2 put: 1. ^number",
             "LargeNegativeInteger class>>testMinimum | number | "
             "number := self new: 8. number digitAt: 8 put: 128. ^number",
         }) {
        static_cast<void>(st80::loadQualifiedBootstrapMethod(kernel.heap, kernel.objects, source));
    }

    kernel.expectInteger("SmallInteger minVal digitAt: 8", 128);
    kernel.expectInteger("SmallInteger minVal digitLength", 8);
    kernel.expectInteger("255 digitLength", 1);
    kernel.expectInteger("256 digitLength", 2);
    kernel.expectInteger("-256 digitAt: 1", 0);
    kernel.expectInteger("-256 digitAt: 2", 1);
    kernel.expectInteger("256 digitAt: 9", 0);
    kernel.expectError("256 digitAt: 0", "digit index must be positive");
    kernel.expectError("256 digitAt: 1 put: 0", "SmallInteger digits are immutable");
    kernel.expectInteger("LargePositiveInteger testWideValue digitLength", 10);
    kernel.expectInteger("LargePositiveInteger testWideValue digitAt: 9", 1);
    kernel.expectInteger("LargePositiveInteger testWideValue digitAt: 11", 0);
    kernel.expectInteger("LargePositiveInteger testWideValue truncated digitLength", 9);
    kernel.expectInteger("LargePositiveInteger testWideValue highBit", 65);
    kernel.expectInteger("(LargePositiveInteger new: 0) truncated", 0);
    kernel.expectInteger("(LargePositiveInteger new: 1) highBit", 0);
    kernel.expectInteger("LargePositiveInteger testBoxedValue truncated", 511);
    kernel.expectInteger("LargePositiveInteger testBoxedValue hash", 511);
    kernel.expectInteger("LargeNegativeInteger testMinimum truncated", std::numeric_limits<std::int64_t>::min());
    kernel.expectBoolean("LargeNegativeInteger testMinimum = SmallInteger minVal", true);
    kernel.expectBoolean("SmallInteger minVal = LargeNegativeInteger testMinimum", true);
    kernel.expectBoolean("(LargeNegativeInteger new: 1) = 0", true);
    kernel.expectBoolean("0 = (LargeNegativeInteger new: 1)", true);
    kernel.expectBoolean("LargePositiveInteger testBoxedValue = 510", false);
    kernel.expectBoolean("511 < LargePositiveInteger testBoxedValue", false);
    kernel.expectBoolean("512 > LargePositiveInteger testBoxedValue", true);
    kernel.expectBoolean("LargePositiveInteger testWideValue > SmallInteger maxVal", true);
    kernel.expectBoolean("LargePositiveInteger testWideValue negated < SmallInteger minVal", true);
    kernel.expectBoolean("LargePositiveInteger testWideValue negated < (1 / 2)", true);
    kernel.expectBoolean("(1 / 2) < LargePositiveInteger testWideValue", true);
    kernel.expectBoolean("(1 / 2) = LargePositiveInteger testWideValue", false);
    kernel.expectBoolean("LargePositiveInteger testWideValue = (1 / 2)", false);
    kernel.expectString("LargePositiveInteger testWideValue printString", "18446744073709551616");
    kernel.expectString("LargePositiveInteger testWideValue negated printString", "-18446744073709551616");
    kernel.expectString("(LargePositiveInteger testWideValue + 255) printStringRadix: 16", "100000000000000FF");
    kernel.expectString("(255 - LargePositiveInteger testWideValue) printStringRadix: 16", "-FFFFFFFFFFFFFF01");
    kernel.expectString("(LargePositiveInteger testWideValue - 1) printString", "18446744073709551615");
    kernel.expectString("(LargePositiveInteger testWideValue * -256) printStringRadix: 16", "-1000000000000000000");
    kernel.expectInteger("LargePositiveInteger testWideValue + LargePositiveInteger testWideValue negated", 0);
    kernel.expectInteger("5 - LargePositiveInteger testBoxedValue", -506);
    kernel.expectInteger("LargePositiveInteger testBoxedValue * 0", 0);
    kernel.expectInteger("LargePositiveInteger testBoxedValue / 7", 73);
    kernel.expectInteger("1022 / LargePositiveInteger testBoxedValue", 2);
    kernel.expectInteger("LargePositiveInteger testBoxedValue quo: 2", 255);
    kernel.expectError("LargeNegativeInteger testMinimum quo: -1", "invalid or out-of-range SmallInteger quotient");
    kernel.expectError("LargePositiveInteger testWideValue / 2", "wide integer division is unavailable");
    kernel.expectError("LargeNegativeInteger testMinimum highBit", "highBit requires a nonnegative integer");
    kernel.expectError("Float new", "Float values require a VM representation");
    kernel.expectError("Float new: 1", "Float values require a VM representation");
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"computesMagnitudeAndIntegerProtocolInSmalltalk", computesMagnitudeAndIntegerProtocolInSmalltalk},
        TestCase{"computesAndComparesReducedFractions", computesAndComparesReducedFractions},
        TestCase{"truncatesAndRoundsFractions", truncatesAndRoundsFractions},
        TestCase{"bindsAndChecksBlueBookBitPrimitives", bindsAndChecksBlueBookBitPrimitives},
        TestCase{"characterFactoriesReturnCanonicalCharacters", characterFactoriesReturnCanonicalCharacters},
        TestCase{"representsTimesAsSmalltalkValues", representsTimesAsSmalltalkValues},
        TestCase{"representsGregorianDatesAsSmalltalkValues", representsGregorianDatesAsSmalltalkValues},
        TestCase{"readsBlueBookClockWords", readsBlueBookClockWords},
        TestCase{"generatesTheHistoricalRandomSequenceFromASeed", generatesTheHistoricalRandomSequenceFromASeed},
        TestCase{"computesWithLargeIntegerDigitStorage", computesWithLargeIntegerDigitStorage},
    };
    return st80::test::runTests(argc, argv, cases);
}
