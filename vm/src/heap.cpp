#include "heap.hpp"
#include "heap_layout.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace st80 {
namespace {

// Blue Book indexed lengths reserve the largest unsigned 16-bit value.
constexpr std::size_t maximumInstanceSlots = 65534;

} // namespace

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
    return appendObject(allocate({klass, Format::instance, 0, fieldCount, 0, 0, {}, fieldCount}));
}

Oop Heap::newClass(std::string_view name, Oop klass, Oop superclass, std::size_t fieldCount) {
    if (name.empty() || namedClasses_.contains(name)) {
        throw std::invalid_argument("Class name must be nonempty and unique");
    }
    if (superclass != Oop{}) {
        static_cast<void>(block(superclass, Format::classObject));
    }
    auto storage = allocate({klass, Format::classObject, 0, fieldCount, name.size(), 0, superclass, fieldCount});
    std::memcpy(bytePayload(storage.get()).data(), name.data(), name.size());
    return appendNamedObject(namedClasses_, name, std::move(storage));
}

std::optional<Oop> Heap::findClass(std::string_view name) const {
    const auto found = namedClasses_.find(name);
    return found == namedClasses_.end() ? std::nullopt : std::optional{found->second};
}

std::vector<Oop> Heap::namedClasses() const {
    std::vector<Oop> classes;
    classes.reserve(namedClasses_.size());
    for (const auto& entry : namedClasses_) {
        classes.push_back(entry.second);
    }
    return classes;
}

std::optional<Oop> Heap::findGlobalAssociation(std::string_view name) const {
    if (!specialObjects_ || specialObjects_->systemDictionary == Oop{}) {
        return std::nullopt;
    }
    const auto key = findSymbol(name);
    if (!key) {
        return std::nullopt;
    }

    // A SystemDictionary uses Dictionary's indexed slots to hold its Associations.
    const auto associationClass = findClass("Association").value();
    const auto entries = storagePointers(block(specialObjects_->systemDictionary), false);
    for (const auto association : entries) {
        if (association != Oop{} && classOf(association) == associationClass &&
            fields(association).front() == *key) {
            return association;
        }
    }
    return std::nullopt;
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

const Heap::ClassLayout& Heap::classLayout(Oop klass) const {
    for (auto current = klass; current != Oop{}; current = header(block(current)).superclass) {
        const auto layout = classLayouts_.find(current.index_);
        if (layout != classLayouts_.end()) {
            return layout->second;
        }
    }
    static const ClassLayout empty;
    return empty;
}

void Heap::setClassLayout(Oop klass, std::span<const std::string_view> ownVariables,
                          std::optional<IndexingKind> indexing) {
    installClassLayout(klass, extendClassLayout(classLayout(superclassOf(klass)), ownVariables, indexing));
}

Heap::ClassLayout Heap::extendClassLayout(ClassLayout layout, std::span<const std::string_view> ownVariables,
                                          std::optional<IndexingKind> indexing) {
    if (ownVariables.size() > maximumInstanceSlots - layout.variables.size()) {
        throw std::invalid_argument("Too many fixed instance variables");
    }
    if (indexing) {
        if (layout.indexing != IndexingKind::none && *indexing != layout.indexing) {
            throw std::invalid_argument("A class cannot change its inherited indexed format");
        }
        layout.indexing = *indexing;
    }
    for (const auto name : ownVariables) {
        if (name.empty() || std::ranges::find(layout.variables, name) != layout.variables.end()) {
            throw std::invalid_argument("Instance variable names must be nonempty and unique");
        }
        layout.variables.emplace_back(name);
    }
    if ((layout.indexing == IndexingKind::bytes || layout.indexing == IndexingKind::words) &&
        !layout.variables.empty()) {
        throw std::invalid_argument("Raw indexed objects cannot have fixed pointer fields");
    }
    return layout;
}

void Heap::installClassLayout(Oop klass, ClassLayout layout) {
    if (!classLayouts_.try_emplace(klass.index_, std::move(layout)).second) {
        throw std::invalid_argument("Class layout already installed");
    }
}

std::span<const std::string> Heap::instanceVariableNames(Oop klass) const {
    return classLayout(klass).variables;
}

bool Heap::inheritsNamedClass(Oop klass, std::string_view name) const {
    const auto ancestor = findClass(name);
    if (!ancestor) {
        return false;
    }
    for (auto current = klass; current != Oop{}; current = header(block(current)).superclass) {
        if (current == *ancestor) {
            return true;
        }
    }
    return false;
}

std::optional<Oop> Heap::instantiate(Oop klass, std::optional<std::size_t> indexedSize) {
    if (!isClass(klass)) {
        return std::nullopt;
    }
    // The VM initializes these representations and the canonical singletons separately.
    constexpr std::string_view specialized[]{
        "SmallInteger", "Character", "Boolean", "UndefinedObject", "Symbol",
        "CompiledMethod", "ByteWriteBuffer", "Behavior",
    };
    for (auto current = klass; current != Oop{}; current = superclassOf(current)) {
        if (std::ranges::find(specialized, className(current)) != std::end(specialized)) {
            return std::nullopt;
        }
    }

    const auto& layout = classLayout(klass);
    const auto indexable = layout.indexing != IndexingKind::none;
    if (indexable != indexedSize.has_value()) {
        return std::nullopt;
    }
    const auto count = indexedSize.value_or(0);
    const auto fixedCount = layout.variables.size();
    if (count > maximumInstanceSlots - fixedCount) {
        return std::nullopt;
    }

    auto format = Format::instance;
    auto slotCount = fixedCount;
    std::size_t byteCount = 0;
    switch (layout.indexing) {
    case IndexingKind::none:
        break;
    case IndexingKind::pointers:
        format = Format::indexedPointers;
        slotCount += count;
        break;
    case IndexingKind::words:
        format = Format::wordStorage;
        byteCount = count * sizeof(std::uint16_t);
        break;
    case IndexingKind::bytes:
        format = inheritsNamedClass(klass, "String") ? Format::string : Format::byteStorage;
        byteCount = count;
        break;
    }
    auto storage = allocate({klass, format, 0, slotCount, byteCount, 0, {}, fixedCount});
    std::ranges::fill(slots(storage.get()), nilObject());
    std::ranges::fill(bytePayload(storage.get()), std::byte{0});
    return appendObject(std::move(storage));
}

std::size_t Heap::numericItemWidth(Format format) noexcept {
    switch (format) {
    case Format::wordStorage: return sizeof(std::uint16_t);
    case Format::byteStorage:
    case Format::string:
    case Format::symbol: return 1;
    default: return 0;
    }
}

std::optional<std::size_t> Heap::indexedSize(Oop object) const {
    if (object == Oop{}) {
        return std::nullopt;
    }
    const auto& metadata = header(block(object));
    if (metadata.format == Format::indexedPointers) {
        return metadata.slotCount - metadata.fixedSlotCount;
    }
    const auto width = numericItemWidth(metadata.format);
    if (width == 0) {
        return std::nullopt;
    }
    return metadata.byteCount / width;
}

std::span<Oop> Heap::storagePointers(std::byte* storage, bool includeFixed) {
    const auto& metadata = header(storage);
    if (!isPointerFieldFormat(metadata.format)) {
        return {};
    }
    return slots(storage).subspan(includeFixed ? 0 : metadata.fixedSlotCount);
}

std::optional<Heap::StorageValue> Heap::storageAt(Oop object, std::size_t index, bool includeFixed) const {
    if (object == Oop{}) {
        return std::nullopt;
    }
    auto* storage = block(object);
    const auto pointers = storagePointers(storage, includeFixed);
    if (index < pointers.size()) {
        return pointers[index];
    }
    index -= pointers.size();
    const auto width = numericItemWidth(header(storage).format);
    const auto bytes = bytePayload(storage);
    if (width == 0 || index >= bytes.size() / width) {
        return std::nullopt;
    }
    if (width == 1) {
        return std::to_integer<std::uint16_t>(bytes[index]);
    }
    std::uint16_t word{};
    std::memcpy(&word, bytes.data() + index * width, sizeof(word));
    return word;
}

bool Heap::exchangeIndexedPointers(Oop first, Oop second) {
    if (first == Oop{} || second == Oop{}) {
        return false;
    }
    if (header(block(first)).format != Format::indexedPointers ||
        header(block(second)).format != Format::indexedPointers ||
        inheritsNamedClass(classOf(first), "ContextPart") ||
        inheritsNamedClass(classOf(second), "ContextPart")) {
        return false;
    }
    std::swap(objects_[first.index_ - 1], objects_[second.index_ - 1]);
    return true;
}

bool Heap::canStoreFields(Oop object) const {
    if (object == Oop{}) {
        return false;
    }
    const auto& metadata = header(block(object));
    return metadata.format != Format::symbol && findClass("Character") != metadata.klass &&
        (metadata.format != Format::string || !inheritsNamedClass(metadata.klass, "Symbol"));
}

bool Heap::storeBytes(Oop object, std::span<const std::byte> bytes) {
    if (!canStoreFields(object)) {
        return false;
    }
    auto* storage = block(object);
    auto target = bytePayload(storage);
    if (numericItemWidth(header(storage).format) != 1 || target.size() < bytes.size()) {
        return false;
    }
    std::ranges::copy(bytes, target.begin());
    return true;
}

bool Heap::storeAt(Oop object, std::size_t index, Oop value, bool includeFixed) {
    if (!canStoreFields(object)) {
        return false;
    }
    auto* storage = block(object);
    const auto pointers = storagePointers(storage, includeFixed);
    if (index < pointers.size()) {
        pointers[index] = value;
        return true;
    }
    index -= pointers.size();
    const auto width = numericItemWidth(header(storage).format);
    const auto bytes = bytePayload(storage);
    if (width == 0 || index >= bytes.size() / width || !isSmallInteger(value)) {
        return false;
    }
    const auto integer = smallIntegerValue(value);
    if (integer < 0 || integer > (width == 1 ? 255 : 65535)) {
        return false;
    }
    if (width == 1) {
        bytes[index] = static_cast<std::byte>(integer);
    } else {
        const auto word = static_cast<std::uint16_t>(integer);
        std::memcpy(bytes.data() + index * width, &word, sizeof(word));
    }
    return true;
}

Oop Heap::newBoolean(Oop klass, bool value) {
    auto storage = allocate({klass, Format::boolean, 0, 0, 1});
    bytePayload(storage.get()).front() = static_cast<std::byte>(value);
    return appendObject(std::move(storage));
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
    return appendObject(std::move(storage));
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
    return appendObject(allocateString(klass, text));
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
    return appendNamedObject(internedSymbols_, spelling, allocateString(symbolClass, spelling, Format::symbol));
}

std::optional<Oop> Heap::findSymbol(std::string_view spelling) const {
    const auto found = internedSymbols_.find(spelling);
    return found == internedSymbols_.end() ? std::nullopt : std::optional{found->second};
}

bool Heap::isSymbol(Oop object) const {
    return object != Oop{} && header(block(object)).format == Format::symbol;
}

std::unique_ptr<std::byte[]> Heap::allocateString(Oop klass, std::string_view text, Format format) const {
    auto storage = allocate({klass, format, 0, 0, text.size()});
    std::ranges::copy(std::as_bytes(std::span{text}), bytePayload(storage.get()).begin());
    return storage;
}

bool Heap::isString(Oop object) const {
    if (object == Oop{}) {
        return false;
    }
    const auto format = header(block(object)).format;
    return format == Format::string || format == Format::symbol;
}

std::string_view Heap::stringValue(Oop object) const {
    auto* storage = block(object);
    const auto format = header(storage).format;
    if (format != Format::string && format != Format::symbol) {
        throw std::invalid_argument("Unexpected Smalltalk object format");
    }
    const auto payload = bytePayload(storage);
    return {reinterpret_cast<const char*>(payload.data()), payload.size()};
}

Oop Heap::newByteWriteBuffer(Oop klass, Oop stringClass) {
    if (stringClass != Oop{}) {
        static_cast<void>(block(stringClass));
    }
    auto storage = allocate({klass, Format::byteWriteBuffer, 0, 1, 0});
    // The slot identifies the String class to use when copying out the contents.
    slots(storage.get()).front() = stringClass;
    return appendObject(std::move(storage));
}

bool Heap::isByteWriteBuffer(Oop object) const {
    return object != Oop{} && header(block(object)).format == Format::byteWriteBuffer;
}

void Heap::appendByte(Oop buffer, std::byte byte) {
    static_cast<void>(block(buffer, Format::byteWriteBuffer));
    byteBuffers_[buffer.index_].push_back(static_cast<char>(byte));
    recordAllocation(1);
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
    return appendObject(std::move(storage));
}

unsigned int Heap::primitiveNumber(Oop method) const {
    return header(block(method, Format::compiledMethod)).primitiveNumber;
}

std::size_t Heap::temporaryCount(Oop method) const {
    return header(block(method, Format::compiledMethod)).temporaryCount;
}

bool Heap::isCompiledMethod(Oop method) const {
    return method != Oop{} && header(block(method)).format == Format::compiledMethod;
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

void Heap::installMethod(Oop klass, Oop selector, Oop method, std::string_view source) {
    // Resolve every handle before changing the method table. The selector is used by identity.
    static_cast<void>(fieldBlock(klass));
    static_cast<void>(block(selector));
    static_cast<void>(block(method, Format::compiledMethod));
    methods_.insert_or_assign({klass.index_, selector.index_}, InstalledMethod{method, std::string{source}});
}

std::optional<Oop> Heap::lookupLocalMethod(Oop klass, Oop selector) const {
    const auto entry = methods_.find({klass.index_, selector.index_});
    return entry == methods_.end() ? std::nullopt : std::optional{entry->second.method};
}

std::optional<Oop> Heap::lookupMethod(Oop klass, Oop selector) const {
    for (auto current = klass; auto* storage = findBlock(current); current = header(storage).superclass) {
        if (const auto method = lookupLocalMethod(current, selector)) {
            return method;
        }
    }
    return std::nullopt;
}

std::vector<Heap::LocalMethod> Heap::localMethods(Oop klass) const {
    std::vector<LocalMethod> result;
    for (auto entry = methods_.lower_bound({klass.index_, 0});
         entry != methods_.end() && entry->first.first == klass.index_; ++entry) {
        const auto selector = Oop{entry->first.second};
        const auto& source = entry->second.source;
        if (isSymbol(selector)) {
            result.push_back({stringValue(selector), source.empty() ? std::nullopt
                : std::optional{std::string_view{source}}});
        }
    }
    std::ranges::sort(result, {}, &LocalMethod::selector);
    return result;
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
    return format == Format::instance || format == Format::indexedPointers || format == Format::classObject;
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
    return appendObject(std::move(storage));
}

Oop Heap::appendObject(std::unique_ptr<std::byte[]> storage) {
    const auto size = blockSize(header(storage.get()));
    objects_.push_back(std::move(storage));
    recordAllocation(size);
    return Oop(objects_.size());
}

void Heap::recordAllocation(std::size_t bytes) noexcept {
    allocatedBytes_ += std::min(bytes, std::numeric_limits<std::size_t>::max() - allocatedBytes_);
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

std::byte* Heap::findBlock(Oop object) const noexcept {
    return object.index_ == 0 || object.index_ > objects_.size() ? nullptr : objects_[object.index_ - 1].get();
}

std::byte* Heap::block(Oop object) const {
    auto* storage = findBlock(object);
    if (storage == nullptr) {
        throw std::out_of_range("Invalid Smalltalk object handle");
    }
    return storage;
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

std::size_t Heap::blockSize(const Header& metadata) noexcept {
    return sizeof(Header) + metadata.slotCount * sizeof(Oop) + metadata.byteCount;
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
