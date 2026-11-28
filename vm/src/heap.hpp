#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace st80 {

class Heap;

// Handles belong to their allocating heap. The default handle is empty.
class Oop {
public:
    constexpr Oop() = default;
    constexpr bool operator==(const Oop&) const = default;

private:
    friend class Heap;
    explicit constexpr Oop(std::size_t index) : index_(index) {}

    std::size_t index_ = 0;
};

class Heap {
public:
    Heap() = default;
    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;

    [[nodiscard]] Oop newInstance(Oop klass, std::size_t fieldCount);
    [[nodiscard]] Oop newCompiledMethod(
        Oop klass, std::span<const Oop> literals, std::span<const std::byte> bytecodes);

    [[nodiscard]] Oop classOf(Oop object) const;
    // Allows classes to refer to each other during bootstrap.
    void setClass(Oop object, Oop klass);

    void installMethod(Oop klass, Oop selector, Oop method);
    [[nodiscard]] std::optional<Oop> lookupMethod(Oop klass, Oop selector) const;

    // Views remain valid for the lifetime of the heap.
    [[nodiscard]] std::span<Oop> fields(Oop object);
    [[nodiscard]] std::span<const Oop> literals(Oop method) const;
    [[nodiscard]] std::span<const std::byte> bytecodes(Oop method) const;

private:
    enum class Format { instance, compiledMethod };

    struct alignas(Oop) Header {
        Oop klass;
        Format format;
        std::size_t slotCount;
        std::size_t bytecodeCount;
    };

    [[nodiscard]] std::unique_ptr<std::byte[]> allocate(Header metadata) const;
    [[nodiscard]] std::byte* block(Oop object) const;
    [[nodiscard]] std::byte* block(Oop object, Format expected) const;

    static Header& header(std::byte* storage);
    static std::span<Oop> slots(std::byte* storage);
    static std::span<std::byte> code(std::byte* storage);

    std::vector<std::unique_ptr<std::byte[]>> objects_;
    std::map<std::pair<std::size_t, std::size_t>, Oop> methods_;
};

} // namespace st80
