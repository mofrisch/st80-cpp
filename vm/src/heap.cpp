#include "heap.hpp"
#include "heap_layout.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace st80 {

std::size_t detail::checkedHeapObjectSize(std::size_t headerSize, std::size_t slotCount,
                                         std::size_t byteCount) {
    // Check the remaining capacity before multiplying the slot count or adding the byte counts.
    const auto capacity = std::numeric_limits<std::size_t>::max() - headerSize;
    if (byteCount > capacity || slotCount > (capacity - byteCount) / sizeof(Oop)) {
        throw std::length_error("Smalltalk object size overflow");
    }
    return headerSize + slotCount * sizeof(Oop) + byteCount;
}

Oop Heap::newInstance(Oop klass, std::size_t fieldCount) {
    objects_.push_back(allocate({klass, Format::instance, 0, fieldCount, 0}));
    return Oop(objects_.size());
}

Oop Heap::newClass(std::string_view name, Oop klass, Oop superclass, std::size_t fieldCount) {
    if (name.empty() || namedClasses_.contains(name)) {
        throw std::invalid_argument("Class name must be nonempty and unique");
    }
    if (superclass != Oop{}) {
        static_cast<void>(block(superclass, Format::classObject));
    }
    auto storage = allocate({klass, Format::classObject, 0, fieldCount, name.size(), 0, superclass});
    std::memcpy(bytePayload(storage.get()).data(), name.data(), name.size());
    return appendNamedObject(namedClasses_, name, std::move(storage));
}

std::optional<Oop> Heap::findClass(std::string_view name) const {
    const auto found = namedClasses_.find(name);
    return found == namedClasses_.end() ? std::nullopt : std::optional{found->second};
}

bool Heap::isClass(Oop object) const {
    return object != Oop{} && header(block(object)).format == Format::classObject;
}

std::string_view Heap::className(Oop object) const {
    const auto bytes = bytePayload(block(object, Format::classObject));
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

Oop Heap::superclassOf(Oop klass) const {
    return header(block(klass, Format::classObject)).superclass;
}

Oop Heap::newBoolean(Oop klass, bool value) {
    auto storage = allocate({klass, Format::boolean, 0, 0, 1});
    bytePayload(storage.get()).front() = static_cast<std::byte>(value);
    objects_.push_back(std::move(storage));
    return Oop(objects_.size());
}

std::optional<bool> Heap::asBoolean(Oop object) const {
    if (object == Oop{}) {
        return std::nullopt;
    }
    auto* storage = block(object);
    if (header(storage).format != Format::boolean) {
        return std::nullopt;
    }
    return bytePayload(storage).front() != std::byte{0};
}

std::optional<Oop> Heap::booleanObject(bool value) const noexcept {
    if (!specialObjects_) {
        return std::nullopt;
    }
    return value ? specialObjects_->trueObject : specialObjects_->falseObject;
}

Oop Heap::nilObject() const noexcept {
    return specialObjects_ ? specialObjects_->nilObject : Oop{};
}

std::optional<Oop> Heap::characterObject(unsigned char code) const noexcept {
    if (!specialObjects_) {
        return std::nullopt;
    }
    return specialObjects_->characters[code];
}

Oop Heap::newSmallInteger(Oop klass, std::int64_t value) {
    auto storage = allocate({klass, Format::smallInteger, 0, 0, sizeof(value)});
    std::memcpy(bytePayload(storage.get()).data(), &value, sizeof(value));
    objects_.push_back(std::move(storage));
    return Oop(objects_.size());
}

std::optional<Oop> Heap::smallIntegerConstant(std::int64_t value) const noexcept {
    if (!specialObjects_ || value < -1 || value > 2) {
        return std::nullopt;
    }
    return specialObjects_->smallIntegerConstants[static_cast<std::size_t>(value + 1)];
}

Oop Heap::newSmallIntegerFromSize(std::size_t value) {
    if (!std::in_range<std::int64_t>(value)) {
        throw std::overflow_error("Size exceeds SmallInteger range");
    }
    const auto klass = specialObjects_ ? specialObjects_->smallIntegerClass : Oop{};
    return newSmallInteger(klass, static_cast<std::int64_t>(value));
}

bool Heap::isSmallInteger(Oop object) const {
    return object != Oop{} && header(block(object)).format == Format::smallInteger;
}

std::int64_t Heap::smallIntegerValue(Oop object) const {
    const auto payload = bytePayload(block(object, Format::smallInteger));
    std::int64_t value{};
    std::memcpy(&value, payload.data(), sizeof(value));
    return value;
}

Oop Heap::newString(Oop klass, std::string_view text) {
    objects_.push_back(allocateString(klass, text));
    return Oop(objects_.size());
}

Oop Heap::internSymbol(std::string_view spelling) {
    const auto symbolClass = findClass("Symbol").value_or(Oop{});
    if (const auto found = internedSymbols_.find(spelling); found != internedSymbols_.end()) {
        const auto symbol = found->second;
        if (symbolClass != Oop{} && classOf(symbol) == Oop{}) {
            setClass(symbol, symbolClass);
        }
        return symbol;
    }
    return appendNamedObject(internedSymbols_, spelling, allocateString(symbolClass, spelling));
}

std::optional<Oop> Heap::findSymbol(std::string_view spelling) const {
    const auto found = internedSymbols_.find(spelling);
    return found == internedSymbols_.end() ? std::nullopt : std::optional{found->second};
}

std::unique_ptr<std::byte[]> Heap::allocateString(Oop klass, std::string_view text) const {
    auto storage = allocate({klass, Format::string, 0, 0, text.size()});
    std::ranges::copy(std::as_bytes(std::span{text}), bytePayload(storage.get()).begin());
    return storage;
}

bool Heap::isString(Oop object) const {
    return object != Oop{} && header(block(object)).format == Format::string;
}

std::string_view Heap::stringValue(Oop object) const {
    const auto payload = bytePayload(block(object, Format::string));
    return {reinterpret_cast<const char*>(payload.data()), payload.size()};
}

Oop Heap::newByteWriteBuffer(Oop klass, Oop stringClass) {
    if (stringClass != Oop{}) {
        static_cast<void>(block(stringClass));
    }
    auto storage = allocate({klass, Format::byteWriteBuffer, 0, 1, 0});
    // The slot identifies the String class to use when copying out the contents.
    slots(storage.get()).front() = stringClass;
    objects_.push_back(std::move(storage));
    return Oop(objects_.size());
}

bool Heap::isByteWriteBuffer(Oop object) const {
    return object != Oop{} && header(block(object)).format == Format::byteWriteBuffer;
}

void Heap::appendByte(Oop buffer, std::byte byte) {
    static_cast<void>(block(buffer, Format::byteWriteBuffer));
    byteBuffers_[buffer.index_].push_back(static_cast<char>(byte));
}

Oop Heap::byteWriteBufferContents(Oop buffer) {
    const auto stringClass = slots(block(buffer, Format::byteWriteBuffer)).front();
    const auto entry = byteBuffers_.find(buffer.index_);
    const auto bytes = entry == byteBuffers_.end() ? std::string_view{} : std::string_view{entry->second};
    return newString(stringClass, bytes);
}

Oop Heap::newCompiledMethod(Oop klass, std::span<const Oop> literals,
    std::span<const std::byte> bytecodes, unsigned int primitiveNumber, std::size_t temporaryCount) {
    if (klass == Oop{}) {
        klass = findClass("CompiledMethod").value_or(Oop{});
    }
    auto storage = allocate(
        {klass, Format::compiledMethod, primitiveNumber, literals.size(), bytecodes.size(), temporaryCount});
    std::ranges::copy(literals, slots(storage.get()).begin());
    std::ranges::copy(bytecodes, bytePayload(storage.get()).begin());
    objects_.push_back(std::move(storage));
    return Oop(objects_.size());
}

unsigned int Heap::primitiveNumber(Oop method) const {
    return header(block(method, Format::compiledMethod)).primitiveNumber;
}

std::size_t Heap::temporaryCount(Oop method) const {
    return header(block(method, Format::compiledMethod)).temporaryCount;
}

Oop Heap::classOf(Oop object) const {
    return header(block(object)).klass;
}

void Heap::setClass(Oop object, Oop klass) {
    if (klass != Oop{}) {
        static_cast<void>(block(klass));
    }
    header(block(object)).klass = klass;
}

void Heap::installMethod(Oop klass, Oop selector, Oop method) {
    // Resolve every handle before changing the method table. The selector is used by identity.
    static_cast<void>(fieldBlock(klass));
    static_cast<void>(block(selector));
    static_cast<void>(block(method, Format::compiledMethod));
    methods_.insert_or_assign({klass.index_, selector.index_}, method);
}

std::optional<Oop> Heap::lookupMethod(Oop klass, Oop selector) const {
    for (auto current = klass; current.index_ != 0 && current.index_ <= objects_.size();
         current = header(objects_[current.index_ - 1].get()).superclass) {
        const auto entry = methods_.find({current.index_, selector.index_});
        if (entry != methods_.end()) {
            return entry->second;
        }
    }
    return std::nullopt;
}

std::span<Oop> Heap::fields(Oop object) {
    return slots(fieldBlock(object));
}

std::span<const Oop> Heap::fields(Oop object) const {
    return slots(fieldBlock(object));
}

bool Heap::hasPointerFields(Oop object) const {
    return object != Oop{} && isPointerFieldFormat(header(block(object)).format);
}

bool Heap::isPointerFieldFormat(Format format) noexcept {
    return format == Format::instance || format == Format::classObject;
}

std::byte* Heap::fieldBlock(Oop object) const {
    auto* storage = block(object);
    if (!isPointerFieldFormat(header(storage).format)) {
        throw std::invalid_argument("Unexpected Smalltalk object format");
    }
    return storage;
}

std::span<const Oop> Heap::literals(Oop method) const {
    return slots(block(method, Format::compiledMethod));
}

std::span<const std::byte> Heap::bytecodes(Oop method) const {
    return bytePayload(block(method, Format::compiledMethod));
}

Oop Heap::appendNamedObject(NameTable& names, std::string_view name, std::unique_ptr<std::byte[]> storage) {
    const auto count = objects_.size();
    // Reserve room before registering the name so appending the object cannot fail.
    if (count == objects_.capacity()) {
        objects_.reserve(std::max(count + 1, std::min(objects_.max_size(), count * 2)));
    }
    const Oop object{count + 1};
    names.emplace(name, object);
    objects_.push_back(std::move(storage));
    return object;
}

std::unique_ptr<std::byte[]> Heap::allocate(Header metadata) const {
    // Bootstrap objects may have an empty class handle until their classes exist.
    if (metadata.klass != Oop{}) {
        static_cast<void>(block(metadata.klass));
    }

    const auto size = detail::checkedHeapObjectSize(sizeof(Header), metadata.slotCount, metadata.byteCount);
    auto storage = std::make_unique_for_overwrite<std::byte[]>(size);

    // Construct typed objects in the byte buffer and initialize every slot to an empty handle.
    std::construct_at(reinterpret_cast<Header*>(storage.get()), metadata);
    if (metadata.slotCount != 0) {
        new (storage.get() + sizeof(Header)) Oop[metadata.slotCount]{};
    }
    return storage;
}

std::byte* Heap::block(Oop object) const {
    if (object.index_ == 0 || object.index_ > objects_.size()) {
        throw std::out_of_range("Invalid Smalltalk object handle");
    }
    return objects_[object.index_ - 1].get();
}

std::byte* Heap::block(Oop object, Format expected) const {
    auto* storage = block(object);
    if (header(storage).format != expected) {
        throw std::invalid_argument("Unexpected Smalltalk object format");
    }
    return storage;
}

Heap::Header& Heap::header(std::byte* storage) {
    return *std::launder(reinterpret_cast<Header*>(storage));
}

std::span<Oop> Heap::slots(std::byte* storage) {
    const auto count = header(storage).slotCount;
    if (count == 0) {
        return {};
    }
    return {std::launder(reinterpret_cast<Oop*>(storage + sizeof(Header))), count};
}

std::span<std::byte> Heap::bytePayload(std::byte* storage) {
    const auto& metadata = header(storage);
    return {
        storage + sizeof(Header) + metadata.slotCount * sizeof(Oop),
        metadata.byteCount
    };
}

} // namespace st80
