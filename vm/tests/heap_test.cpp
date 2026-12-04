#include "heap.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

using st80::Heap;
using st80::Oop;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

} // namespace

int main() {
    Heap heap;

    // Model a bootstrap class whose class reference can only be set after allocation.
    const auto klass = heap.newInstance({}, 0);
    heap.setClass(klass, klass);
    require(heap.classOf(klass) == klass, "Bootstrap class reference was lost");

    const auto instance = heap.newInstance(klass, 2);
    auto fields = heap.fields(instance);
    require(fields.size() == 2 && fields[0] == Oop{}, "Fields should start empty");
    fields[0] = instance;

    std::array literals{instance, klass};
    std::array code{std::byte{0x01}, std::byte{0x00}, std::byte{0xff}};
    const auto method = heap.newCompiledMethod(klass, literals, code);

    // Change the source buffers to catch a method that borrows either payload.
    literals[0] = {};
    code[0] = std::byte{0x02};

    const auto methodLiterals = heap.literals(method);
    const auto methodCode = heap.bytecodes(method);
    require(heap.classOf(method) == klass, "Method class reference was lost");
    require(methodLiterals.size() == 2 && methodLiterals[0] == instance &&
            methodLiterals[1] == klass, "Method must own its literals");
    require(std::ranges::equal(methodCode,
            std::array{std::byte{0x01}, std::byte{0x00}, std::byte{0xff}}),
            "Method must own all its bytecodes");
    const auto literalBytes = std::as_bytes(methodLiterals);
    require(methodCode.data() == literalBytes.data() + literalBytes.size(),
            "Bytecodes must directly follow literals within the method block");

    const auto noLiterals = heap.newCompiledMethod(klass, {}, code);
    require(heap.literals(noLiterals).empty() &&
            std::ranges::equal(heap.bytecodes(noLiterals), code),
            "Methods can contain bytecodes without literals");
    const auto empty = heap.newCompiledMethod(klass, {}, {});
    require(heap.literals(empty).empty() && heap.bytecodes(empty).empty(),
            "Empty method should have no payload");

    // Keep the original views alive while allocating more objects to catch moved payloads.
    for (int index = 0; index < 32; ++index) {
        static_cast<void>(heap.newInstance(klass, 0));
    }
    require(heap.bytecodes(method).data() == methodCode.data() &&
            heap.fields(instance).data() == fields.data() && fields[0] == instance,
            "Handles and payloads must stay valid when the heap grows");
}
