#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace st80 {

class Heap;
struct BootstrapObjects;

enum class IndexingKind { none, pointers, words, bytes };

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

    using RootVisitor = std::function<void(Oop)>;

    // Keeps a native scope's handles alive across collection. The owner stays accessible
    // until the scope ends. The callback only enumerates roots. Scopes end in stack order.
    class RootScope {
    public:
        RootScope(Heap& heap, const void* owner, void (*visit)(const void*, const RootVisitor&)) noexcept;
        ~RootScope();
        RootScope(const RootScope&) = delete;
        RootScope& operator=(const RootScope&) = delete;

    private:
        friend class Heap;
        Heap& heap_;
        RootScope* previous_;
        const void* owner_;
        void (*visit_)(const void*, const RootVisitor&);
    };

    struct CollectionStats {
        std::size_t reclaimedObjects = 0;
        // Includes heap blocks and the used bytes of reclaimed writer buffers.
        std::size_t reclaimedBytes = 0;
    };

    // Include native handles that must survive and have no registered RootScope.
    [[nodiscard]] CollectionStats collect(std::span<const Oop> roots = {});
    [[nodiscard]] std::size_t collectionCount() const noexcept { return collectionCount_; }
    // Enables collection at interpreter safepoints after this many allocated bytes.
    // Automatic collection starts disabled. A threshold of zero disables it again.
    void setCollectionThreshold(std::size_t bytes) noexcept { collectionThreshold_ = bytes; }
    void collectIfNeeded();

    [[nodiscard]] Oop newInstance(Oop klass, std::size_t fieldCount);
    [[nodiscard]] Oop newClass(std::string_view name, Oop klass, Oop superclass = {},
                               std::size_t fieldCount = 0);
    [[nodiscard]] std::optional<Oop> findClass(std::string_view name) const;
    // Enumerates the native class registry, including metaclasses, in name order.
    [[nodiscard]] std::vector<Oop> namedClasses() const;
    [[nodiscard]] std::optional<Oop> findGlobalAssociation(std::string_view name) const;
    [[nodiscard]] bool isClass(Oop object) const;
    [[nodiscard]] std::string_view className(Oop object) const;
    [[nodiscard]] Oop superclassOf(Oop klass) const;
    // Install each class layout after its superclass so inherited slots keep their offsets.
    void setClassLayout(Oop klass, std::span<const std::string_view> ownVariables,
                        std::optional<IndexingKind> indexing = std::nullopt);
    [[nodiscard]] std::span<const std::string> instanceVariableNames(Oop klass) const;
    [[nodiscard]] std::optional<Oop> instantiate(Oop klass, std::optional<std::size_t> indexedSize = std::nullopt);

    using StorageValue = std::variant<Oop, std::uint16_t>;
    // Offsets are zero-based. Reflective access can include the fixed fields.
    [[nodiscard]] std::optional<std::size_t> indexedSize(Oop object) const;
    [[nodiscard]] std::optional<StorageValue> storageAt(Oop object, std::size_t index, bool includeFixed) const;
    bool storeAt(Oop object, std::size_t index, Oop value, bool includeFixed);
    // Replaces the first bytes of mutable byte-indexed storage after validating the whole range.
    bool storeBytes(Oop object, std::span<const std::byte> bytes);
    bool exchangeIndexedPointers(Oop first, Oop second);
    [[nodiscard]] bool canStoreFields(Oop object) const;

    [[nodiscard]] Oop newBoolean(Oop klass, bool value);
    [[nodiscard]] std::optional<bool> asBoolean(Oop object) const;
    [[nodiscard]] std::optional<Oop> characterObject(unsigned char code) const noexcept;
    // Returns the canonical Boolean installed by the bootstrap, if present.
    [[nodiscard]] std::optional<Oop> booleanObject(bool value) const noexcept;
    [[nodiscard]] Oop nilObject() const noexcept;

    [[nodiscard]] Oop newSmallInteger(Oop klass, std::int64_t value);
    // Returns a canonical operand for the four compact integer pushes after bootstrap.
    [[nodiscard]] std::optional<Oop> smallIntegerConstant(std::int64_t value) const noexcept;
    // Checks that the size fits a SmallInteger and uses the heap's bootstrap class.
    [[nodiscard]] Oop newSmallIntegerFromSize(std::size_t value);
    [[nodiscard]] bool isSmallInteger(Oop object) const;
    [[nodiscard]] std::int64_t smallIntegerValue(Oop object) const;

    [[nodiscard]] Oop newString(Oop klass, std::string_view text);
    // Reuses the same immutable Symbol for each spelling within this heap.
    [[nodiscard]] Oop internSymbol(std::string_view spelling);
    [[nodiscard]] std::optional<Oop> findSymbol(std::string_view spelling) const;
    [[nodiscard]] bool isSymbol(Oop object) const;
    [[nodiscard]] bool isString(Oop object) const;
    // The returned view refers to the heap's own copy and stays valid while the object is live.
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
    [[nodiscard]] bool isCompiledMethod(Oop method) const;

    [[nodiscard]] Oop classOf(Oop object) const;
    // Allows classes to refer to each other during bootstrap.
    void setClass(Oop object, Oop klass);

    // Replaces any method already installed for this class and selector.
    void installMethod(Oop klass, Oop selector, Oop method, std::string_view source = {});
    [[nodiscard]] std::optional<Oop> lookupLocalMethod(Oop klass, Oop selector) const;
    // Checks the receiver's class first, then searches its superclass chain.
    [[nodiscard]] std::optional<Oop> lookupMethod(Oop klass, Oop selector) const;
    struct LocalMethod {
        std::string_view selector;
        std::optional<std::string_view> source;
    };
    // Lists local methods with Symbol selectors in selector order. Views last while their entries are installed.
    [[nodiscard]] std::vector<LocalMethod> localMethods(Oop klass) const;

    [[nodiscard]] bool hasPointerFields(Oop object) const;
    // These views remain valid while the underlying block is live, even when the heap grows.
    [[nodiscard]] std::span<Oop> fields(Oop object);
    [[nodiscard]] std::span<const Oop> fields(Oop object) const;
    [[nodiscard]] std::span<const Oop> literals(Oop method) const;
    [[nodiscard]] std::span<const std::byte> bytecodes(Oop method) const;

private:
    friend BootstrapObjects bootstrap(Heap& heap);
    friend void loadBootstrapClasses(Heap&, std::string_view, std::span<const std::string_view>);
    friend Oop defineBootstrapSubclass(Heap&, Oop, std::string_view, std::string_view);

    enum class Format {
        instance, indexedPointers, byteStorage, wordStorage, classObject,
        compiledMethod, smallInteger, string, symbol, boolean, byteWriteBuffer
    };

    struct ClassLayout {
        IndexingKind indexing = IndexingKind::none;
        std::vector<std::string> variables;
    };

    [[nodiscard]] static ClassLayout extendClassLayout(ClassLayout inherited,
        std::span<const std::string_view> ownVariables, std::optional<IndexingKind> indexing);
    void installClassLayout(Oop klass, ClassLayout layout);

    struct SpecialObjects {
        Oop smallIntegerClass;
        Oop nilObject;
        Oop trueObject;
        Oop falseObject;
        Oop invalidExpression;
        Oop systemDictionary;
        std::array<Oop, 4> smallIntegerConstants;
        std::array<Oop, 256> characters;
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
        Oop superclass{};
        std::size_t fixedSlotCount = 0;
    };

    using NameTable = std::map<std::string, Oop, std::less<>>;

    struct InstalledMethod {
        Oop method;
        std::string source;
    };

    [[nodiscard]] std::unique_ptr<std::byte[]> allocate(Header metadata) const;
    [[nodiscard]] std::unique_ptr<std::byte[]> allocateString(Oop klass, std::string_view text,
                                                             Format format = Format::string) const;
    [[nodiscard]] Oop appendObject(std::unique_ptr<std::byte[]> storage);
    [[nodiscard]] Oop appendNamedObject(NameTable& names, std::string_view name, std::unique_ptr<std::byte[]> storage);
    void recordAllocation(std::size_t bytes) noexcept;
    [[nodiscard]] std::byte* findBlock(Oop object) const noexcept;
    [[nodiscard]] std::byte* block(Oop object) const;
    [[nodiscard]] std::byte* block(Oop object, Format expected) const;
    [[nodiscard]] std::byte* fieldBlock(Oop object) const;
    static bool isPointerFieldFormat(Format format) noexcept;
    static std::size_t numericItemWidth(Format format) noexcept;
    [[nodiscard]] const ClassLayout& classLayout(Oop klass) const;
    [[nodiscard]] bool inheritsNamedClass(Oop klass, std::string_view name) const;
    static std::span<Oop> storagePointers(std::byte* storage, bool includeFixed);

    static Header& header(std::byte* storage);
    static std::size_t blockSize(const Header& metadata) noexcept;
    static std::span<Oop> slots(std::byte* storage);
    static std::span<std::byte> bytePayload(std::byte* storage);

    // Each block has its own allocation, so growing the handle table leaves payloads in place.
    std::vector<std::unique_ptr<std::byte[]>> objects_;
    std::map<std::pair<std::size_t, std::size_t>, InstalledMethod> methods_;
    NameTable namedClasses_;
    NameTable internedSymbols_;
    std::map<std::size_t, ClassLayout> classLayouts_;
    // Writer payloads grow independently of their fixed heap blocks.
    std::map<std::size_t, std::string> byteBuffers_;
    std::optional<SpecialObjects> specialObjects_;
    RootScope* activeRoots_ = nullptr;
    std::size_t allocatedBytes_ = 0;
    std::size_t collectionThreshold_ = 0;
    std::size_t collectionCount_ = 0;
};

} // namespace st80
