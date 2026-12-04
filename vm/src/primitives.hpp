#pragma once

#include "heap.hpp"

#include <optional>
#include <span>

namespace st80 {

enum class Primitive : unsigned int {
    none = 0,
    smallIntegerAdd = 1,
    objectClass = 111
};

// An empty optional requests bytecode fallback. An engaged optional can hold an empty Oop.
[[nodiscard]] std::optional<Oop> tryPrimitive(const Heap& heap, Heap* allocationHeap,
                                             Primitive primitive, Oop receiver,
                                             std::span<const Oop> arguments);

} // namespace st80
