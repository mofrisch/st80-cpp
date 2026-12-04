#include "primitives.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <istream>
#include <limits>
#include <mutex>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace st80 {
namespace {

class SmalltalkError final : public std::runtime_error {
public:
    SmalltalkError(Oop message, std::string_view text)
        : std::runtime_error(std::string{text}), message_(message) {}

    [[nodiscard]] Oop message() const { return message_; }

private:
    Oop message_;
};

BootstrapObjects readCompilerBindings(const Heap& heap, Oop method, const char* invalidBindings) {
    const auto bindings = heap.literals(method);
    if (bindings.size() != bootstrapCompilerBindings.size()) {
        throw std::runtime_error(invalidBindings);
    }

    BootstrapObjects objects{};
    for (std::size_t index = 0; index < bindings.size(); ++index) {
        objects.*bootstrapCompilerBindings[index] = bindings[index];
    }
    return objects;
}

using namespace std::chrono;

constexpr auto unixEpochOffset = duration_cast<seconds>(sys_days{1970y / January / 1} -
                                                        sys_days{1901y / January / 1}).count();
const auto millisecondClockStart = steady_clock::now();

std::array<std::byte, 4> clockBytes(Primitive primitive) {
    const auto ticks = primitive == Primitive::secondsClock
        ? duration_cast<seconds>(system_clock::now().time_since_epoch()).count() + unixEpochOffset
        : duration_cast<milliseconds>(steady_clock::now() - millisecondClockStart).count();
    const auto counter = static_cast<std::uint32_t>(ticks);
    // Both Blue Book counters expose the least significant byte first.
    return {
        static_cast<std::byte>(counter & 0xFF),
        static_cast<std::byte>((counter >> 8) & 0xFF),
        static_cast<std::byte>((counter >> 16) & 0xFF),
        static_cast<std::byte>(counter >> 24),
    };
}

std::optional<std::int64_t> localClockOffset(std::uint32_t secondClock) {
    const auto unixSeconds = static_cast<std::int64_t>(secondClock) - unixEpochOffset;
    if (!std::in_range<std::time_t>(unixSeconds)) {
        return std::nullopt;
    }
    const auto utcTime = static_cast<std::time_t>(unixSeconds);
    // Copy the host conversion while holding the lock for localtime's shared storage.
    static std::mutex calendarMutex;
    const std::lock_guard lock(calendarMutex);
    const auto* local = std::localtime(&utcTime);
    if (local == nullptr) {
        return std::nullopt;
    }
    const auto localDay = sys_days{year{local->tm_year + 1900} /
                                   month{static_cast<unsigned>(local->tm_mon + 1)} /
                                   day{static_cast<unsigned>(local->tm_mday)}};
    const auto localHour = hours{local->tm_hour} + minutes{local->tm_min} + seconds{local->tm_sec};
    return ((localDay.time_since_epoch() + localHour) - seconds{unixSeconds}).count();
}

unsigned char checkedByte(const Heap& heap, Oop argument) {
    const auto byte = heap.smallIntegerValue(argument);
    if (byte < 0 || byte > 255) {
        throw std::out_of_range("nextPutByte: requires a byte from 0 to 255");
    }
    return static_cast<unsigned char>(byte);
}

std::optional<std::size_t> storageIndex(const Heap& heap, Oop argument) {
    if (!heap.isSmallInteger(argument)) {
        return std::nullopt;
    }
    const auto index = heap.smallIntegerValue(argument);
    if (index < 1 || !std::in_range<std::size_t>(index - 1)) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(index - 1);
}

std::optional<std::int64_t> shiftedSmallInteger(std::int64_t value, std::int64_t offset) {
    if (offset < 0) {
        // A right shift extends the sign even when the offset is wider than the value.
        const auto shift = offset <= -63 ? 63u : static_cast<unsigned>(-offset);
        return value >> shift;
    }
    if (value == 0) {
        return 0;
    }
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
    if (offset >= 64 || value < (minimum >> offset) || value > (maximum >> offset)) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(value) << offset);
}

} // namespace

std::optional<Oop> tryPrimitive(const Heap& heap, Heap* allocationHeap, Primitive primitive,
                               Oop receiver, std::span<const Oop> arguments,
                               const TerminalInput* input, std::ostream* output, Oop method) {
    switch (primitive) {
    case Primitive::objectIdentity: {
        if (arguments.size() != 1) {
            return std::nullopt;
        }
        const auto argument = arguments.front();
        // Smalltalk-80 encodes SmallInteger values in their object pointers.
        // Equal values therefore have equal identity even though our heap boxes them.
        const auto identical = receiver == argument ||
            (heap.isSmallInteger(receiver) && heap.isSmallInteger(argument) &&
             heap.smallIntegerValue(receiver) == heap.smallIntegerValue(argument));
        return heap.booleanObject(identical);
    }
    case Primitive::objectClass:
        if (arguments.empty()) {
            return heap.classOf(receiver);
        }
        return std::nullopt;
    case Primitive::objectError:
        if (arguments.size() == 1 && heap.isString(arguments.front())) {
            throw SmalltalkError(arguments.front(), heap.stringValue(arguments.front()));
        }
        return std::nullopt;
    case Primitive::behaviorCanUnderstand:
        if (arguments.size() == 1 && heap.isClass(receiver)) {
            return heap.booleanObject(heap.lookupMethod(receiver, arguments.front()).has_value());
        }
        return std::nullopt;
    case Primitive::behaviorInstSize:
        if (arguments.empty() && allocationHeap != nullptr && heap.isClass(receiver)) {
            return allocationHeap->newSmallIntegerFromSize(heap.instanceVariableNames(receiver).size());
        }
        return std::nullopt;
    case Primitive::metaclassSoleInstance: {
        if (!arguments.empty() || !heap.isClass(receiver) || heap.findClass("Metaclass") != heap.classOf(receiver)) {
            return std::nullopt;
        }
        const auto name = heap.className(receiver);
        constexpr std::string_view suffix = " class";
        const auto klass = name.ends_with(suffix) ? heap.findClass(name.substr(0, name.size() - suffix.size()))
                                                 : std::nullopt;
        return klass.value_or(heap.nilObject());
    }
    case Primitive::compiledMethodNumLiterals:
    case Primitive::compiledMethodPrimitive:
    case Primitive::compiledMethodBytecodeSize: {
        if (!arguments.empty() || allocationHeap == nullptr || !heap.isCompiledMethod(receiver)) {
            return std::nullopt;
        }
        if (primitive == Primitive::compiledMethodNumLiterals) {
            return allocationHeap->newSmallIntegerFromSize(heap.literals(receiver).size());
        }
        if (primitive == Primitive::compiledMethodPrimitive) {
            return allocationHeap->newSmallIntegerFromSize(heap.primitiveNumber(receiver));
        }
        return allocationHeap->newSmallIntegerFromSize(heap.bytecodes(receiver).size());
    }
    case Primitive::compiledMethodLiteralAt:
    case Primitive::compiledMethodBytecodeAt: {
        if (arguments.size() != 1 || !heap.isCompiledMethod(receiver)) {
            return std::nullopt;
        }
        const auto index = storageIndex(heap, arguments.front());
        if (!index) {
            return std::nullopt;
        }
        if (primitive == Primitive::compiledMethodLiteralAt) {
            const auto literals = heap.literals(receiver);
            return *index < literals.size() ? std::optional{literals[*index]} : std::nullopt;
        }
        const auto bytecodes = heap.bytecodes(receiver);
        if (allocationHeap == nullptr || *index >= bytecodes.size()) {
            return std::nullopt;
        }
        return allocationHeap->newSmallIntegerFromSize(std::to_integer<unsigned>(bytecodes[*index]));
    }
    case Primitive::characterValue: {
        if (arguments.size() != 1 || heap.findClass("Character") != receiver ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        const auto value = heap.smallIntegerValue(arguments.front());
        if (value < 0 || value > 255) {
            return std::nullopt;
        }
        return heap.characterObject(static_cast<unsigned char>(value));
    }
    case Primitive::secondsClock:
    case Primitive::millisecondsClock:
        if (arguments.size() != 1 || allocationHeap == nullptr ||
            !allocationHeap->storeBytes(arguments.front(), clockBytes(primitive))) {
            return std::nullopt;
        }
        return receiver;
    case Primitive::localClockOffset: {
        if (arguments.size() != 1 || allocationHeap == nullptr || !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        const auto instant = heap.smallIntegerValue(arguments.front());
        if (!std::in_range<std::uint32_t>(instant)) {
            return std::nullopt;
        }
        const auto offset = localClockOffset(static_cast<std::uint32_t>(instant));
        if (!offset) {
            return std::nullopt;
        }
        return allocationHeap->newSmallInteger(heap.classOf(arguments.front()), *offset);
    }
    case Primitive::basicAt:
    case Primitive::objectInstVarAt: {
        if (arguments.size() != 1) {
            return std::nullopt;
        }
        const auto index = storageIndex(heap, arguments.front());
        if (!index) {
            return std::nullopt;
        }
        const auto slot = heap.storageAt(receiver, *index, primitive == Primitive::objectInstVarAt);
        if (!slot) {
            return std::nullopt;
        }
        if (const auto* pointer = std::get_if<Oop>(&*slot)) {
            return *pointer;
        }
        if (allocationHeap == nullptr) {
            return std::nullopt;
        }
        return allocationHeap->newSmallIntegerFromSize(std::get<std::uint16_t>(*slot));
    }
    case Primitive::basicAtPut:
    case Primitive::objectInstVarAtPut: {
        if (arguments.size() != 2 || allocationHeap == nullptr) {
            return std::nullopt;
        }
        const auto index = storageIndex(heap, arguments.front());
        if (!index || !allocationHeap->storeAt(receiver, *index, arguments[1],
                                              primitive == Primitive::objectInstVarAtPut)) {
            return std::nullopt;
        }
        return arguments[1];
    }
    case Primitive::basicNew:
    case Primitive::basicNewWithSize: {
        if (allocationHeap == nullptr) {
            return std::nullopt;
        }
        if (primitive == Primitive::basicNew) {
            return arguments.empty() ? allocationHeap->instantiate(receiver, std::nullopt) : std::nullopt;
        }
        if (arguments.size() != 1 || !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        const auto count = heap.smallIntegerValue(arguments.front());
        if (!std::in_range<std::size_t>(count)) {
            return std::nullopt;
        }
        return allocationHeap->instantiate(receiver, static_cast<std::size_t>(count));
    }
    case Primitive::become:
        if (arguments.size() == 1 && allocationHeap != nullptr &&
            allocationHeap->exchangeIndexedPointers(receiver, arguments.front())) {
            return receiver;
        }
        return std::nullopt;
    case Primitive::className:
    case Primitive::classSuperclass: {
        if (!arguments.empty() || !heap.isClass(receiver)) {
            return std::nullopt;
        }
        if (primitive == Primitive::classSuperclass) {
            const auto superclass = heap.superclassOf(receiver);
            return superclass == Oop{} ? heap.nilObject() : superclass;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("Class name requires a mutable heap");
        }
        const auto name = heap.className(receiver);
        if (heap.findClass("Metaclass") == heap.classOf(receiver)) {
            return allocationHeap->newString(heap.findClass("String").value_or(Oop{}), name);
        }
        return allocationHeap->internSymbol(name);
    }
    case Primitive::smallIntegerAdd:
    case Primitive::smallIntegerSubtract: {
        if (arguments.size() != 1 || !heap.isSmallInteger(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        const auto subtract = primitive == Primitive::smallIntegerSubtract;
        if (allocationHeap == nullptr) {
            throw std::runtime_error(subtract ? "SmallInteger subtraction requires a mutable heap"
                                              : "SmallInteger addition requires a mutable heap");
        }

        const auto left = heap.smallIntegerValue(receiver);
        const auto right = heap.smallIntegerValue(arguments.front());
        constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
        constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
        if (subtract) {
            // Check the difference directly since negating the minimum integer would overflow.
            if ((right > 0 && left < minimum + right) || (right < 0 && left > maximum + right)) {
                throw std::overflow_error("SmallInteger subtraction overflow");
            }
            return allocationHeap->newSmallInteger(heap.classOf(receiver), left - right);
        }
        // Check both bounds before performing signed addition.
        if ((right > 0 && left > maximum - right) || (right < 0 && left < minimum - right)) {
            throw std::overflow_error("SmallInteger addition overflow");
        }
        return allocationHeap->newSmallInteger(heap.classOf(receiver), left + right);
    }
    case Primitive::smallIntegerLessThan:
    case Primitive::smallIntegerGreaterThan:
    case Primitive::smallIntegerEqual: {
        if (arguments.size() != 1 || !heap.isSmallInteger(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }

        const auto left = heap.smallIntegerValue(receiver);
        const auto right = heap.smallIntegerValue(arguments.front());
        switch (primitive) {
        case Primitive::smallIntegerLessThan:
            return heap.booleanObject(left < right);
        case Primitive::smallIntegerGreaterThan:
            return heap.booleanObject(left > right);
        default:
            return heap.booleanObject(left == right);
        }
    }
    case Primitive::smallIntegerMultiply: {
        if (arguments.size() != 1 || !heap.isSmallInteger(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("SmallInteger multiplication requires a mutable heap");
        }

        const auto left = heap.smallIntegerValue(receiver);
        const auto right = heap.smallIntegerValue(arguments.front());
        const auto magnitude = [](std::int64_t value) {
            const auto bits = static_cast<std::uint64_t>(value);
            return value < 0 ? std::uint64_t{0} - bits : bits;
        };
        // The negative bound has one more unit of magnitude than the positive bound.
        constexpr auto maximum = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        const auto limit = maximum + ((left < 0) != (right < 0));
        const auto factor = magnitude(right);
        if (factor != 0 && magnitude(left) > limit / factor) {
            throw std::overflow_error("SmallInteger multiplication overflow");
        }
        return allocationHeap->newSmallInteger(heap.classOf(receiver), left * right);
    }
    case Primitive::smallIntegerBitAnd:
    case Primitive::smallIntegerBitOr:
    case Primitive::smallIntegerBitXor:
    case Primitive::smallIntegerBitShift: {
        if (arguments.size() != 1 || !heap.isSmallInteger(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("SmallInteger bit operation requires a mutable heap");
        }
        const auto left = heap.smallIntegerValue(receiver);
        const auto right = heap.smallIntegerValue(arguments.front());
        std::optional<std::int64_t> value;
        switch (primitive) {
        case Primitive::smallIntegerBitAnd:
            value = left & right;
            break;
        case Primitive::smallIntegerBitOr:
            value = left | right;
            break;
        case Primitive::smallIntegerBitXor:
            value = left ^ right;
            break;
        default:
            value = shiftedSmallInteger(left, right);
            break;
        }
        if (!value) {
            return std::nullopt;
        }
        return allocationHeap->newSmallInteger(heap.classOf(receiver), *value);
    }
    case Primitive::smallIntegerModulo:
    case Primitive::smallIntegerFloorDivide:
    case Primitive::smallIntegerQuotient: {
        if (arguments.size() != 1 || !heap.isSmallInteger(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("SmallInteger division requires a mutable heap");
        }

        const auto dividend = heap.smallIntegerValue(receiver);
        const auto divisor = heap.smallIntegerValue(arguments.front());
        // Both C++ division and remainder overflow for the minimum integer divided by -1.
        const auto overflows = dividend == std::numeric_limits<std::int64_t>::min() && divisor == -1;
        if (primitive == Primitive::smallIntegerQuotient) {
            if (divisor == 0 || overflows) {
                return std::nullopt;
            }
            return allocationHeap->newSmallInteger(heap.classOf(receiver), dividend / divisor);
        }
        if (divisor == 0) {
            throw std::domain_error("SmallInteger division by zero");
        }

        const auto modulo = primitive == Primitive::smallIntegerModulo;
        if (overflows) {
            if (!modulo) {
                throw std::overflow_error("SmallInteger floor division overflow");
            }
            return allocationHeap->newSmallInteger(heap.classOf(receiver), 0);
        }

        const auto remainder = dividend % divisor;
        auto value = modulo ? remainder : dividend / divisor;
        // Smalltalk rounds the quotient down and gives a nonzero remainder the divisor's sign.
        if (remainder != 0 && (remainder < 0) != (divisor < 0)) {
            value += modulo ? divisor : -1;
        }
        return allocationHeap->newSmallInteger(heap.classOf(receiver), value);
    }
    case Primitive::size: {
        if (!arguments.empty()) {
            return std::nullopt;
        }
        const auto size = heap.indexedSize(receiver);
        if (!size) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error(heap.isString(receiver) ? "String size requires a mutable heap"
                                                            : "Indexed size requires a mutable heap");
        }
        return allocationHeap->newSmallIntegerFromSize(*size);
    }
    case Primitive::nextByte: {
        if (!arguments.empty()) {
            return std::nullopt;
        }
        if (input == nullptr || allocationHeap == nullptr) {
            throw std::runtime_error("nextByte requires a mutable heap and an input stream");
        }

        using Traits = std::istream::traits_type;
        const auto value = input->stream.get();
        if (!Traits::eq_int_type(value, Traits::eof())) {
            const auto byte = static_cast<unsigned char>(Traits::to_char_type(value));
            return allocationHeap->newSmallInteger(input->smallIntegerClass, byte);
        }
        if (input->stream.eof() && !input->stream.bad()) {
            return input->nilObject;
        }
        throw std::runtime_error("nextByte failed to read from the input stream");
    }
    case Primitive::stringAt:
    case Primitive::stringByteAt: {
        if (arguments.size() != 1 || !heap.isString(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        const auto returnsCharacter = primitive == Primitive::stringAt;
        if (!returnsCharacter && allocationHeap == nullptr) {
            throw std::runtime_error("String byteAt: requires a mutable heap");
        }

        const auto index = heap.smallIntegerValue(arguments.front());
        const auto bytes = heap.stringValue(receiver);
        // Check the one-based index before converting it to a byte offset.
        if (index < 1 || std::cmp_greater(index, bytes.size())) {
            if (returnsCharacter) {
                return std::nullopt;
            }
            throw std::out_of_range("String byteAt: index out of range");
        }
        const auto byte = static_cast<unsigned char>(bytes[static_cast<std::size_t>(index - 1)]);
        if (returnsCharacter) {
            return heap.characterObject(byte);
        }
        return allocationHeap->newSmallInteger(heap.classOf(arguments.front()), byte);
    }
    case Primitive::stringAtPut: {
        if (allocationHeap == nullptr || arguments.size() != 2 || !heap.isString(receiver) ||
            !heap.hasPointerFields(arguments[1]) || heap.findClass("Character") != heap.classOf(arguments[1])) {
            return std::nullopt;
        }
        const auto index = storageIndex(heap, arguments.front());
        const auto character = heap.fields(arguments[1]);
        if (!index || character.empty() || !allocationHeap->storeAt(receiver, *index, character.front(), false)) {
            return std::nullopt;
        }
        return arguments[1];
    }
    case Primitive::byteWriteBufferNextPutByte: {
        if (arguments.size() != 1 || !heap.isByteWriteBuffer(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("nextPutByte: requires a mutable heap");
        }

        const auto byte = checkedByte(heap, arguments.front());
        allocationHeap->appendByte(receiver, static_cast<std::byte>(byte));
        return arguments.front();
    }
    case Primitive::byteWriteBufferContents:
        if (!arguments.empty() || !heap.isByteWriteBuffer(receiver)) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("ByteWriteBuffer contents requires a mutable heap");
        }
        return allocationHeap->byteWriteBufferContents(receiver);
    case Primitive::terminalOutputNextPutByte: {
        if (arguments.size() != 1 || !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        if (output == nullptr) {
            throw std::runtime_error("nextPutByte: requires an output stream");
        }

        const auto byte = checkedByte(heap, arguments.front());
        if (!output->put(static_cast<char>(byte))) {
            throw std::runtime_error("nextPutByte: failed to write to the output stream");
        }
        return arguments.front();
    }
    case Primitive::byteWriteBufferNew: {
        if (!arguments.empty() || !heap.isClass(receiver) || method == Oop{}) {
            return std::nullopt;
        }
        // The class-side method carries the String class used for the buffer contents.
        const auto bindings = heap.literals(method);
        if (bindings.size() != 1) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("ByteWriteBuffer new requires a mutable heap");
        }
        return allocationHeap->newByteWriteBuffer(receiver, bindings.front());
    }
    case Primitive::bootstrapEvaluate: {
        if (!arguments.empty() || !heap.isString(receiver) || method == Oop{}) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("String evaluate requires a mutable heap");
        }

        const auto objects = readCompilerBindings(heap, method, "String evaluate requires bootstrap expression bindings");
        Oop expression;
        try {
            expression = compileBootstrapExpression(*allocationHeap, objects, heap.stringValue(receiver));
        } catch (const BootstrapSourceError&) {
            return objects.invalidExpression;
        }
        try {
            return executeMethod(*allocationHeap, expression);
        } catch (const SmalltalkError& error) {
            // Return the Smalltalk error to the caller so the REPL can print it and continue.
            const auto errorClass = heap.findClass("EvaluationError").value();
            const auto result = allocationHeap->instantiate(errorClass).value();
            allocationHeap->fields(result).front() = error.message();
            return result;
        }
    }
    case Primitive::bootstrapCompileMethod: {
        if (arguments.size() != 1 || !heap.isClass(receiver) || !heap.isString(arguments.front()) ||
            method == Oop{}) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("Behavior compile: requires a mutable heap");
        }

        const auto objects = readCompilerBindings(heap, method, "Behavior compile: requires bootstrap compiler bindings");
        try {
            return loadBootstrapMethod(*allocationHeap, objects, receiver, heap.stringValue(arguments.front()));
        } catch (const BootstrapSourceError& error) {
            const auto text = std::string{"Ungültige Methode: "} + error.what();
            throw SmalltalkError(allocationHeap->newString(objects.stringClass, text), text);
        }
    }
    case Primitive::bootstrapDefineSubclass: {
        if (arguments.size() != 2 || !heap.isClass(receiver) || heap.nilObject() == Oop{} ||
            !heap.isSymbol(arguments[0]) || !heap.isString(arguments[1])) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("Class subclass: requires a mutable heap");
        }

        try {
            return defineBootstrapSubclass(*allocationHeap, receiver, heap.stringValue(arguments[0]),
                                           heap.stringValue(arguments[1]));
        } catch (const BootstrapSourceError& error) {
            const auto text = std::string{"Ungültige Klassendefinition: "} + error.what();
            const auto stringClass = heap.findClass("String").value();
            throw SmalltalkError(allocationHeap->newString(stringClass, text), text);
        }
    }
    case Primitive::none:
    default:
        return std::nullopt;
    }
}

} // namespace st80
