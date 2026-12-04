#include "primitives.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"

#include <cstdint>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <utility>

namespace st80 {
namespace {

unsigned char checkedByte(const Heap& heap, Oop argument) {
    const auto byte = heap.smallIntegerValue(argument);
    if (byte < 0 || byte > 255) {
        throw std::out_of_range("nextPutByte: requires a byte from 0 to 255");
    }
    return static_cast<unsigned char>(byte);
}

} // namespace

std::optional<Oop> tryPrimitive(const Heap& heap, Heap* allocationHeap, Primitive primitive,
                               Oop receiver, std::span<const Oop> arguments,
                               const TerminalInput* input, std::ostream* output, Oop method) {
    switch (primitive) {
    case Primitive::objectIdentity:
        if (arguments.size() == 1) {
            return heap.booleanObject(receiver == arguments.front());
        }
        return std::nullopt;
    case Primitive::objectClass:
        if (arguments.empty()) {
            return heap.classOf(receiver);
        }
        return std::nullopt;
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
    case Primitive::smallIntegerEqual: {
        if (arguments.size() != 1 || !heap.isSmallInteger(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }

        const auto left = heap.smallIntegerValue(receiver);
        const auto right = heap.smallIntegerValue(arguments.front());
        return heap.booleanObject(primitive == Primitive::smallIntegerLessThan ? left < right : left == right);
    }
    case Primitive::smallIntegerModulo:
    case Primitive::smallIntegerFloorDivide: {
        if (arguments.size() != 1 || !heap.isSmallInteger(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("SmallInteger division requires a mutable heap");
        }

        const auto dividend = heap.smallIntegerValue(receiver);
        const auto divisor = heap.smallIntegerValue(arguments.front());
        if (divisor == 0) {
            throw std::domain_error("SmallInteger division by zero");
        }

        const auto modulo = primitive == Primitive::smallIntegerModulo;
        // Both C++ division and remainder overflow for the minimum integer divided by -1.
        if (dividend == std::numeric_limits<std::int64_t>::min() && divisor == -1) {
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
    case Primitive::size:
        if (!arguments.empty() || !heap.isString(receiver)) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("String size requires a mutable heap");
        }
        return allocationHeap->newSmallIntegerFromSize(heap.stringValue(receiver).size());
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
    case Primitive::stringByteAt: {
        if (arguments.size() != 1 || !heap.isString(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("String byteAt: requires a mutable heap");
        }

        const auto index = heap.smallIntegerValue(arguments.front());
        const auto bytes = heap.stringValue(receiver);
        // Check the one-based index before converting it to a byte offset.
        if (index < 1 || std::cmp_greater(index, bytes.size())) {
            throw std::out_of_range("String byteAt: index out of range");
        }
        const auto byte = static_cast<unsigned char>(bytes[static_cast<std::size_t>(index - 1)]);
        return allocationHeap->newSmallInteger(heap.classOf(arguments.front()), byte);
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
        if (!arguments.empty() || receiver == Oop{}) {
            return std::nullopt;
        }
        // The class-side method supplies the String class through the buffer class's slot.
        const auto fields = heap.fields(receiver);
        if (fields.size() != 1) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("ByteWriteBuffer new requires a mutable heap");
        }
        return allocationHeap->newByteWriteBuffer(receiver, fields.front());
    }
    case Primitive::bootstrapEvaluate: {
        if (!arguments.empty() || !heap.isString(receiver) || method == Oop{}) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("String evaluate requires a mutable heap");
        }

        const auto bindings = heap.literals(method);
        if (bindings.size() != 8) {
            throw std::runtime_error("String evaluate requires bootstrap expression bindings");
        }
        BootstrapObjects objects{};
        objects.smallIntegerClass = bindings[0];
        objects.yourselfSelector = bindings[1];
        objects.additionSelector = bindings[2];
        objects.nilObject = bindings[3];
        objects.trueObject = bindings[4];
        objects.falseObject = bindings[5];
        objects.subtractionSelector = bindings[7];
        Oop expression;
        try {
            expression = compileBootstrapExpression(*allocationHeap, objects, heap.stringValue(receiver));
        } catch (const BootstrapSourceError&) {
            return bindings[6];
        }
        return executeMethod(*allocationHeap, expression);
    }
    case Primitive::none:
    default:
        return std::nullopt;
    }
}

} // namespace st80
