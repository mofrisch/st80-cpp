#include "primitives.hpp"

#include <cstdint>
#include <limits>
#include <stdexcept>

namespace st80 {

std::optional<Oop> tryPrimitive(const Heap& heap, Heap* allocationHeap, Primitive primitive,
                               Oop receiver, std::span<const Oop> arguments) {
    switch (primitive) {
    case Primitive::objectClass:
        if (arguments.empty()) {
            return heap.classOf(receiver);
        }
        return std::nullopt;
    case Primitive::smallIntegerAdd: {
        if (arguments.size() != 1 || !heap.isSmallInteger(receiver) ||
            !heap.isSmallInteger(arguments.front())) {
            return std::nullopt;
        }
        if (allocationHeap == nullptr) {
            throw std::runtime_error("SmallInteger addition requires a mutable heap");
        }

        const auto left = heap.smallIntegerValue(receiver);
        const auto right = heap.smallIntegerValue(arguments.front());
        constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
        constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
        // Check both bounds before performing signed addition.
        if ((right > 0 && left > maximum - right) || (right < 0 && left < minimum - right)) {
            throw std::overflow_error("SmallInteger addition overflow");
        }
        return allocationHeap->newSmallInteger(heap.classOf(receiver), left + right);
    }
    case Primitive::none:
    default:
        return std::nullopt;
    }
}

} // namespace st80
