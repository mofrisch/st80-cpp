#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace st80 {

class Heap;
struct BootstrapObjects;

// An Oop is a one-based index into its owning heap. Zero is the empty handle.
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

    [[nodiscard]] Oop newBoolean(Oop klass, bool value);
    [[nodiscard]] std::optional<bool> asBoolean(Oop object) const;
    // Returns the canonical Boolean installed by the bootstrap, if present.
    [[nodiscard]] std::optional<Oop> booleanObject(bool value) const noexcept;
    [[nodiscard]] Oop nilObject() const noexcept;

    [[nodiscard]] Oop newSmallInteger(Oop klass, std::int64_t value);
    // Checks that the size fits a SmallInteger and uses the heap's bootstrap class.
    [[nodiscard]] Oop newSmallIntegerFromSize(std::size_t value);
    [[nodiscard]] bool isSmallInteger(Oop object) const;
    [[nodiscard]] std::int64_t smallIntegerValue(Oop object) const;

    [[nodiscard]] Oop newString(Oop klass, std::string_view text);
    [[nodiscard]] bool isString(Oop object) const;
    // The returned view refers to the heap's own copy and remains valid until heap destruction.
    [[nodiscard]] std::string_view stringValue(Oop object) const;

    [[nodiscard]] Oop newByteWriteBuffer(Oop klass, Oop stringClass);
    [[nodiscard]] bool isByteWriteBuffer(Oop object) const;
    void appendByte(Oop buffer, std::byte byte);
    [[nodiscard]] Oop byteWriteBufferContents(Oop buffer);

    // Copies the payload into the heap. Primitive number 0 denotes a bytecode-only method.
    // The temporary count includes argument slots, which occupy the start of the frame.
    [[nodiscard]] Oop newCompiledMethod(Oop klass, std::span<const Oop> literals,
        std::span<const std::byte> bytecodes, unsigned int primitiveNumber = 0,
        std::size_t temporaryCount = 0);
    [[nodiscard]] unsigned int primitiveNumber(Oop method) const;
    [[nodiscard]] std::size_t temporaryCount(Oop method) const;

    [[nodiscard]] Oop classOf(Oop object) const;
    // Allows classes to refer to each other during bootstrap.
    void setClass(Oop object, Oop klass);

    // Replaces any method already installed for this class and selector.
    void installMethod(Oop klass, Oop selector, Oop method);
    // Checks the given class only. The heap has no superclass lookup yet.
    [[nodiscard]] std::optional<Oop> lookupMethod(Oop klass, Oop selector) const;

    // These views remain valid until the heap is destroyed, even when it grows.
    [[nodiscard]] std::span<Oop> fields(Oop object);
    [[nodiscard]] std::span<const Oop> fields(Oop object) const;
    [[nodiscard]] std::span<const Oop> literals(Oop method) const;
    [[nodiscard]] std::span<const std::byte> bytecodes(Oop method) const;

private:
    friend BootstrapObjects bootstrap(Heap& heap);

    enum class Format { instance, compiledMethod, smallInteger, string, boolean, byteWriteBuffer };

    struct SpecialObjects {
        Oop smallIntegerClass;
        Oop nilObject;
        Oop trueObject;
        Oop falseObject;
    };

    // Every block starts with this header, followed by Oop slots and then a byte payload.
    // Slots hold object references, including instance fields and method literals.
    // Align the header for the slots that follow.
    // The byte payload holds method bytecodes, scalar values, or string bytes.
    struct alignas(Oop) Header {
        Oop klass;
        Format format;
        unsigned int primitiveNumber;
        std::size_t slotCount;
        std::size_t byteCount;
        std::size_t temporaryCount = 0;
    };

    [[nodiscard]] std::unique_ptr<std::byte[]> allocate(Header metadata) const;
    [[nodiscard]] std::byte* block(Oop object) const;
    [[nodiscard]] std::byte* block(Oop object, Format expected) const;

    static Header& header(std::byte* storage);
    static std::span<Oop> slots(std::byte* storage);
    static std::span<std::byte> bytePayload(std::byte* storage);

    // Each block has its own allocation, so growing the handle table leaves payloads in place.
    std::vector<std::unique_ptr<std::byte[]>> objects_;
    std::map<std::pair<std::size_t, std::size_t>, Oop> methods_;
    // Writer payloads grow independently of their fixed heap blocks.
    std::map<std::size_t, std::string> byteBuffers_;
    std::optional<SpecialObjects> specialObjects_;
};

} // namespace st80
