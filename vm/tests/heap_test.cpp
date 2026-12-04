#include "heap.hpp"
#include "heap_layout.hpp"
#include "test_runner.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string_view>

using st80::Heap;
using st80::Oop;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Exception, typename Operation>
void requireThrows(Operation operation, const char* message) {
    try {
        operation();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error(message);
}

void setsBootstrapClass() {
    Heap heap;

    // Model a bootstrap class whose class reference can only be set after allocation.
    const auto klass = heap.newInstance({}, 0);
    heap.setClass(klass, klass);
    require(heap.classOf(klass) == klass, "Bootstrap class reference was lost");
}

void clearsClassReference() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto instance = heap.newInstance(klass, 0);

    heap.setClass(instance, {});

    require(heap.classOf(instance) == Oop{}, "Setting an empty class handle must clear the class");
}

void initializesInstanceFields() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto instance = heap.newInstance(klass, 2);
    const auto fields = heap.fields(instance);
    require(fields.size() == 2 && fields[0] == Oop{} && fields[1] == Oop{},
            "Fields should start empty");
    fields[0] = instance;
    require(heap.fields(instance)[0] == instance, "Writes through the field view must persist");
}

void rejectsOversizedInstances() {
    Heap heap;

    requireThrows<std::length_error>([&] {
        static_cast<void>(heap.newInstance({}, std::numeric_limits<std::size_t>::max()));
    }, "The heap must reject a field count that overflows the object size");
}

void checksHeapObjectSizeLimits() {
    constexpr auto maximum = std::numeric_limits<std::size_t>::max();
    constexpr auto headerSize = sizeof(std::size_t);
    constexpr auto payloadCapacity = maximum - headerSize;
    constexpr std::size_t slotCount = 1;
    constexpr auto combinedByteCapacity = payloadCapacity - slotCount * sizeof(Oop);

    require(st80::detail::checkedHeapObjectSize(headerSize, slotCount, combinedByteCapacity) == maximum,
            "The largest representable object size must be calculated without overflow");
    requireThrows<std::length_error>([&] {
        static_cast<void>(st80::detail::checkedHeapObjectSize(headerSize, 0, payloadCapacity + 1));
    }, "The heap must reject a byte payload that overflows even without slots");
    requireThrows<std::length_error>([&] {
        static_cast<void>(st80::detail::checkedHeapObjectSize(headerSize, slotCount, combinedByteCapacity + 1));
    }, "The heap must reject an overflow from the combined slot and byte payloads");
}

void rejectsInvalidObjectHandles() {
    Heap heap;
    Heap otherHeap;
    const auto objectInOtherHeap = otherHeap.newInstance({}, 0);

    requireThrows<std::out_of_range>([&] {
        static_cast<void>(heap.classOf(Oop{}));
    }, "An empty handle must be rejected when reading a class");
    requireThrows<std::out_of_range>([&] {
        static_cast<void>(heap.classOf(objectInOtherHeap));
    }, "A handle beyond the heap's object table must be rejected");
}

void storesSmallIntegerWithClass() {
    Heap heap;
    const auto smallIntegerClass = heap.newInstance({}, 0);
    const auto integer = heap.newSmallInteger(smallIntegerClass, 42);

    require(heap.smallIntegerValue(integer) == 42, "SmallInteger must store the value 42");
    require(heap.classOf(integer) == smallIntegerClass, "SmallInteger class reference was lost");
}

void checksSmallIntegerSizeLimits() {
    Heap heap;
    constexpr auto maximumSize = std::numeric_limits<std::size_t>::max();
    constexpr auto maximumInteger = std::numeric_limits<std::int64_t>::max();
    constexpr auto maximum = std::min<std::uintmax_t>(maximumSize, maximumInteger);
    const auto integer = heap.newSmallIntegerFromSize(static_cast<std::size_t>(maximum));

    require(heap.smallIntegerValue(integer) == static_cast<std::int64_t>(maximum),
            "The largest representable size must retain its value");
    require(heap.classOf(integer) == Oop{}, "Before bootstrap an integer can have an empty class handle");
    if constexpr (std::numeric_limits<std::size_t>::digits > std::numeric_limits<std::int64_t>::digits) {
        requireThrows<std::overflow_error>([&] {
            static_cast<void>(heap.newSmallIntegerFromSize(static_cast<std::size_t>(maximum + 1)));
        }, "A size beyond the SmallInteger range must be rejected");
    }
}

void recognizesSmallIntegerFormat() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto integer = heap.newSmallInteger(klass, 0);
    const auto instance = heap.newInstance(klass, 0);

    require(heap.isSmallInteger(integer), "A SmallInteger object must be recognized");
    require(!heap.isSmallInteger(instance), "The class handle alone must not identify a SmallInteger");
    require(!heap.isSmallInteger(Oop{}), "An empty handle must not identify a SmallInteger");
}

void copiesStringPayloadAndKeepsClass() {
    Heap heap;
    const auto stringClass = heap.newInstance({}, 0);
    std::array input{'1', ' ', '+', ' ', '2'};
    const auto object = heap.newString(stringClass, std::string_view{input.data(), input.size()});

    input.fill('x');

    require(heap.stringValue(object) == "1 + 2", "String must own its text bytes");
    require(heap.classOf(object) == stringClass, "String class reference was lost");
}

void storesLengthDelimitedStrings() {
    Heap heap;
    const auto stringClass = heap.newInstance({}, 0);
    const auto empty = heap.newString(stringClass, {});
    constexpr std::string_view input{"a\0b", 3};
    const auto string = heap.newString(stringClass, input);

    require(heap.stringValue(empty).empty(), "An empty string must have an empty payload");
    require(heap.stringValue(string) == input, "A string must preserve bytes after an embedded NUL");
}

void copiesByteWriteBufferContents() {
    Heap heap;
    const auto stringClass = heap.newInstance({}, 0);
    const auto buffer = heap.newByteWriteBuffer({}, stringClass);
    const auto otherBuffer = heap.newByteWriteBuffer({}, {});
    const auto empty = heap.byteWriteBufferContents(buffer);

    heap.appendByte(buffer, std::byte{0x00});
    heap.appendByte(buffer, std::byte{0xFF});
    const auto firstContents = heap.byteWriteBufferContents(buffer);
    const auto firstBytes = heap.stringValue(firstContents);
    heap.appendByte(buffer, std::byte{0x61});
    const auto nextContents = heap.byteWriteBufferContents(buffer);

    require(heap.classOf(empty) == stringClass && heap.stringValue(empty).empty(),
            "An empty buffer must produce an empty String of the requested class");
    require(heap.classOf(firstContents) == stringClass && firstBytes == std::string_view{"\0\xff", 2},
            "The copied String must preserve arbitrary bytes despite later writes");
    require(heap.stringValue(nextContents) == std::string_view{"\0\xff" "a", 3},
            "A new copy must contain all bytes written so far");
    require(heap.stringValue(heap.byteWriteBufferContents(otherBuffer)).empty(),
            "Each write buffer must have its own contents");
}

void rejectsMismatchedObjectFormats() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto instance = heap.newInstance(klass, 0);
    const auto string = heap.newString(klass, "text");

    requireThrows<std::invalid_argument>([&] {
        static_cast<void>(heap.stringValue(instance));
    }, "String access must reject ordinary instances");
    requireThrows<std::invalid_argument>([&] {
        static_cast<void>(heap.smallIntegerValue(string));
    }, "SmallInteger access must reject string objects");
    requireThrows<std::invalid_argument>([&] {
        static_cast<void>(heap.fields(string));
    }, "Instance field access must reject string objects");
}

void storesCompiledMethodPayload() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto instance = heap.newInstance(klass, 0);
    std::array literals{instance, klass};
    std::array code{std::byte{0x20}, std::byte{0x21}, std::byte{0x7C}};
    const auto method = heap.newCompiledMethod(klass, literals, code);

    // Change the source buffers to catch a method that borrows either payload.
    literals[0] = {};
    code[0] = std::byte{0x70};

    const auto methodLiterals = heap.literals(method);
    const auto methodCode = heap.bytecodes(method);
    require(heap.classOf(method) == klass, "Method class reference was lost");
    require(methodLiterals.size() == 2 && methodLiterals[0] == instance &&
            methodLiterals[1] == klass, "Method must own its literals");
    require(std::ranges::equal(methodCode,
            std::array{std::byte{0x20}, std::byte{0x21}, std::byte{0x7C}}),
            "Method must own all its bytecodes");
    const auto literalBytes = std::as_bytes(methodLiterals);
    require(methodCode.data() == literalBytes.data() + literalBytes.size(),
            "Bytecodes must directly follow literals within the method block");
}

void allowsEmptyMethodPayload() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const std::array code{std::byte{0x70}, std::byte{0x7C}};
    const auto noLiterals = heap.newCompiledMethod(klass, {}, code);
    require(heap.literals(noLiterals).empty() &&
            std::ranges::equal(heap.bytecodes(noLiterals), code),
            "Methods can contain bytecodes without literals");
    const auto empty = heap.newCompiledMethod(klass, {}, {});
    require(heap.literals(empty).empty() && heap.bytecodes(empty).empty(),
            "Empty method should have no payload");
}

void keepsPayloadViewsValidAsHeapGrows() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto instance = heap.newInstance(klass, 2);
    const auto fields = heap.fields(instance);
    fields[0] = instance;
    const std::array code{std::byte{0x20}, std::byte{0x7C}};
    const auto method = heap.newCompiledMethod(klass, std::array{instance, klass}, code);
    const auto methodCode = heap.bytecodes(method);

    // Keep the original views alive while allocating more objects to catch moved payloads.
    for (int index = 0; index < 32; ++index) {
        static_cast<void>(heap.newInstance(klass, 0));
    }
    require(heap.bytecodes(method).data() == methodCode.data() &&
            heap.fields(instance).data() == fields.data() && fields[0] == instance,
            "Handles and payloads must stay valid when the heap grows");
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"setsBootstrapClass", setsBootstrapClass},
        TestCase{"clearsClassReference", clearsClassReference},
        TestCase{"initializesInstanceFields", initializesInstanceFields},
        TestCase{"rejectsOversizedInstances", rejectsOversizedInstances},
        TestCase{"checksHeapObjectSizeLimits", checksHeapObjectSizeLimits},
        TestCase{"rejectsInvalidObjectHandles", rejectsInvalidObjectHandles},
        TestCase{"storesSmallIntegerWithClass", storesSmallIntegerWithClass},
        TestCase{"checksSmallIntegerSizeLimits", checksSmallIntegerSizeLimits},
        TestCase{"recognizesSmallIntegerFormat", recognizesSmallIntegerFormat},
        TestCase{"copiesStringPayloadAndKeepsClass", copiesStringPayloadAndKeepsClass},
        TestCase{"storesLengthDelimitedStrings", storesLengthDelimitedStrings},
        TestCase{"copiesByteWriteBufferContents", copiesByteWriteBufferContents},
        TestCase{"rejectsMismatchedObjectFormats", rejectsMismatchedObjectFormats},
        TestCase{"storesCompiledMethodPayload", storesCompiledMethodPayload},
        TestCase{"allowsEmptyMethodPayload", allowsEmptyMethodPayload},
        TestCase{"keepsPayloadViewsValidAsHeapGrows", keepsPayloadViewsValidAsHeapGrows},
    };
    return st80::test::runTests(argc, argv, cases);
}
