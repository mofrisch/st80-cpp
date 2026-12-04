#include "bootstrap.hpp"
#include "heap.hpp"
#include "heap_layout.hpp"
#include "test_runner.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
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

void readsBooleanPayloads() {
    Heap heap;
    const auto trueObject = heap.newBoolean({}, true);
    const auto falseObject = heap.newBoolean({}, false);
    const auto integer = heap.newSmallInteger({}, 1);
    require(heap.asBoolean(trueObject) == true && heap.asBoolean(falseObject) == false,
            "The Boolean payload must preserve both values");
    require(!heap.asBoolean(integer) && !heap.asBoolean(Oop{}),
            "Only Boolean payloads can be read as a Boolean");
}

void registersClassesAndLooksUpInheritedMethods() {
    Heap heap;
    const auto root = heap.newClass("Root", {});
    const auto middle = heap.newClass("Middle", {}, root);
    const auto leaf = heap.newClass("Leaf", {}, middle);
    const auto selector = heap.newInstance({}, 0);
    const auto rootMethod = heap.newCompiledMethod({}, {}, {});
    const auto leafMethod = heap.newCompiledMethod({}, {}, {});
    heap.installMethod(root, selector, rootMethod);

    require(heap.isClass(leaf) && heap.findClass("Leaf") == leaf && heap.className(leaf) == "Leaf",
            "The heap must register the named class object");
    require(heap.superclassOf(leaf) == middle && heap.superclassOf(root) == Oop{},
            "Class objects must record their own superclass");
    require(heap.lookupMethod(leaf, selector) == rootMethod, "Lookup must reach inherited methods");

    heap.installMethod(leaf, selector, leafMethod);
    require(heap.lookupMethod(leaf, selector) == leafMethod && heap.lookupMethod(middle, selector) == rootMethod,
            "A subclass override must leave its superclass method intact");
    require(!heap.findClass("Missing") && !heap.lookupMethod(leaf, root), "Missing classes and methods stay absent");
}

void skipsEmptyGlobalDictionarySlots() {
    Heap heap;
    static_cast<void>(st80::bootstrap(heap));
    const auto dictionary = heap.fields(heap.findGlobalAssociation("Smalltalk").value()).back();
    const auto removed = heap.findGlobalAssociation("Object").value();
    const auto retained = heap.findGlobalAssociation("String").value();
    const auto slots = heap.fields(dictionary);
    const auto entry = std::ranges::find(slots, removed);
    require(entry != slots.end(), "The Object binding must be a slot in the system dictionary");
    *entry = Oop{};

    require(!heap.findGlobalAssociation("Object"), "An empty slot must not resolve its former binding");
    require(heap.findGlobalAssociation("String") == retained, "An empty slot must not interrupt global lookup");
}

void enumeratesLocalMethodSource() {
    Heap heap;
    const auto root = heap.newClass("Root", {});
    const auto child = heap.newClass("Child", {}, root);
    const auto inherited = heap.internSymbol("inherited");
    const auto zeta = heap.internSymbol("zeta");
    const auto alpha = heap.internSymbol("alpha");
    const auto bytecode = heap.newCompiledMethod({}, {}, {});
    const auto unrecognizedSelector = heap.newInstance({}, 0);
    std::string source{"zeta ^self"};
    heap.installMethod(root, inherited, bytecode, "inherited ^nil");
    heap.installMethod(child, zeta, bytecode, source);
    heap.installMethod(child, alpha, bytecode);
    heap.installMethod(child, unrecognizedSelector, bytecode);
    source.clear();

    require(std::ranges::equal(heap.namedClasses(), std::array{child, root}),
            "The named class registry must include each registered class");
    require(!heap.lookupLocalMethod(child, inherited) && heap.lookupMethod(child, inherited) == bytecode,
            "Local lookup must exclude inherited methods");

    const auto methods = heap.localMethods(child);
    require(methods.size() == 2 && methods[0].selector == "alpha" && !methods[0].source &&
            methods[1].selector == "zeta" && methods[1].source == "zeta ^self",
            "Local methods must be sorted and preserve the original source when available");
}

void rejectsInvalidClassDefinitions() {
    Heap heap;
    const auto root = heap.newClass("Root", {});
    const auto instance = heap.newInstance(root, 0);
    requireThrows<std::invalid_argument>([&] {
        static_cast<void>(heap.newClass("", {}));
    }, "A class must have a name");
    requireThrows<std::invalid_argument>([&] {
        static_cast<void>(heap.newClass("Root", {}));
    }, "A class name must be unique");
    requireThrows<std::invalid_argument>([&] {
        static_cast<void>(heap.newClass("Child", {}, instance));
    }, "A superclass must be a class object");
    require(heap.findClass("Root") == root && !heap.findClass("Child"),
            "Invalid class definitions must leave the registry intact");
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
    require(!heap.lookupMethod(objectInOtherHeap, Oop{}), "Method lookup must ignore unknown handles");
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

void internsSymbolsBySpelling() {
    Heap heap;
    std::array spelling{'b', 'y', 't', 'e', 'A', 't', ':'};
    const auto symbol = heap.internSymbol(std::string_view{spelling.data(), spelling.size()});
    spelling.fill('x');
    require(heap.classOf(symbol) == Oop{} && heap.internSymbol("byteAt:") == symbol,
            "Interning before bootstrap must keep the bytes and reuse the same handle");

    const auto stringClass = heap.newClass("String", {});
    const auto symbolClass = heap.newClass("Symbol", {}, stringClass);
    require(heap.internSymbol("byteAt:") == symbol && heap.classOf(symbol) == symbolClass,
            "Registering Symbol must give subsequent lookups the class without changing identity");
    require(heap.internSymbol("byteAt:") == symbol && heap.stringValue(symbol) == "byteAt:",
            "Symbol lookup must keep returning the canonical object and its original contents");

    constexpr std::string_view embeddedNul{"a\0b", 3};
    const auto binary = heap.internSymbol(embeddedNul);
    require(heap.classOf(binary) == symbolClass && heap.isString(binary) && heap.stringValue(binary) == embeddedNul,
            "Symbol must keep all bytes and provide String payload access");
    require(binary != heap.internSymbol("a") && symbol != heap.newString(stringClass, "byteAt:"),
            "Distinct spellings and ordinary Strings must retain separate identities");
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
    require(heap.isCompiledMethod(method) && !heap.isCompiledMethod(instance) && !heap.isCompiledMethod(Oop{}),
            "Only compiled method handles must be recognized as methods");
    require(methodLiterals.size() == 2 && methodLiterals[0] == instance &&
            methodLiterals[1] == klass, "Method must own its literals");
    require(std::ranges::equal(methodCode,
            std::array{std::byte{0x20}, std::byte{0x21}, std::byte{0x7C}}),
            "Method must own all its bytecodes");
    const auto literalBytes = std::as_bytes(methodLiterals);
    require(methodCode.data() == literalBytes.data() + literalBytes.size(),
            "Bytecodes must directly follow literals within the method block");
}

void defaultsToTheRegisteredCompiledMethodClass() {
    Heap heap;
    const auto beforeBootstrap = heap.newCompiledMethod({}, {}, {});
    require(heap.classOf(beforeBootstrap) == Oop{}, "A low-level heap can create methods without a class registry");

    const auto methodClass = heap.newClass("CompiledMethod", {});
    const auto method = heap.newCompiledMethod({}, {}, {});
    require(heap.classOf(method) == methodClass, "A method must use the registered CompiledMethod class by default");

    const auto customClass = heap.newClass("CustomMethod", {}, methodClass);
    const auto custom = heap.newCompiledMethod(customClass, {}, {});
    require(heap.classOf(custom) == customClass, "An explicit CompiledMethod class must take precedence");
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

void collectsUnreachableCyclesAndPreservesRootedIdentity() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto first = heap.newInstance(klass, 1);
    const auto second = heap.newInstance(klass, 1);
    const auto deadFirst = heap.newInstance(klass, 1);
    const auto deadSecond = heap.newInstance(klass, 1);
    const auto firstFields = heap.fields(first);
    firstFields[0] = second;
    heap.fields(second)[0] = first;
    heap.fields(deadFirst)[0] = deadSecond;
    heap.fields(deadSecond)[0] = deadFirst;

    require(heap.collectionCount() == 0, "A new heap must have no collections");
    const auto partial = heap.collect(std::array{first, first, Oop{}});

    require(partial.reclaimedObjects == 2 && partial.reclaimedBytes > 0,
            "Only the unreachable cycle must be reclaimed");
    require(heap.fields(first).data() == firstFields.data() && firstFields[0] == second &&
            heap.fields(second)[0] == first && heap.classOf(second) == klass,
            "Collection must preserve rooted object identity, storage, and transitive references");
    requireThrows<std::out_of_range>([&] {
        static_cast<void>(heap.fields(deadFirst));
    }, "A reclaimed handle must be rejected when reading fields");

    const auto rest = heap.collect(std::array{deadSecond});
    const auto empty = heap.collect();
    require(rest.reclaimedObjects == 3 && rest.reclaimedBytes > partial.reclaimedBytes,
            "Dropping the root must reclaim its cycle and class");
    require(empty.reclaimedObjects == 0 && empty.reclaimedBytes == 0 && heap.collectionCount() == 3,
            "Every collection must report only newly reclaimed objects and bytes");
}

void defersAutomaticCollectionAndHonorsNativeRootScopes() {
    Heap heap;
    const auto visit = [](const void* owner, const Heap::RootVisitor& mark) {
        mark(*static_cast<const Oop*>(owner));
    };
    const auto outer = heap.newInstance({}, 0);
    heap.collectIfNeeded();
    require(heap.collectionCount() == 0, "Automatic collection must initially be disabled");

    heap.setCollectionThreshold(1);
    {
        const Heap::RootScope outerRoot{heap, &outer, visit};
        const auto inner = heap.newInstance({}, 0);
        {
            const Heap::RootScope innerRoot{heap, &inner, visit};
            require(heap.collectionCount() == 0, "Allocations must defer collection to a safepoint");
            heap.collectIfNeeded();
            require(heap.collectionCount() == 1 && heap.fields(outer).empty() && heap.fields(inner).empty(),
                    "A safepoint must retain every active native root");
        }
        heap.collectIfNeeded();
        require(heap.collectionCount() == 1, "The allocation budget must reset after collection");
        require(heap.collect().reclaimedObjects == 1 && heap.fields(outer).empty(),
                "A scope must release its roots while enclosing roots remain live");
    }
    require(heap.collect().reclaimedObjects == 1, "The outer scope must also release its roots");
}

void tracesCompiledMethodLiteralsAndWriteBufferClass() {
    Heap heap;
    const auto stringClass = heap.newInstance({}, 0);
    const auto buffer = heap.newByteWriteBuffer({}, stringClass);
    heap.appendByte(buffer, std::byte{0x78});
    heap.appendByte(buffer, std::byte{0x79});
    const std::array code{std::byte{0x20}, std::byte{0x7C}};
    const auto method = heap.newCompiledMethod({}, std::array{buffer}, code);

    const auto stats = heap.collect(std::array{method});

    require(stats.reclaimedObjects == 0 && heap.literals(method)[0] == buffer &&
            std::ranges::equal(heap.bytecodes(method), code),
            "A rooted method must retain its literals and bytecodes");
    const auto contents = heap.byteWriteBufferContents(buffer);
    require(heap.classOf(contents) == stringClass && heap.stringValue(contents) == "xy",
            "The buffer must retain its String class and native payload");
}

void ignoresHandlesInBytePayloads() {
    Heap heap;
    const auto garbage = heap.newInstance({}, 0);
    const std::array encodedHandle{garbage};
    const auto code = std::as_bytes(std::span{encodedHandle});
    const auto method = heap.newCompiledMethod({}, {}, code);

    const auto stats = heap.collect(std::array{method});

    require(stats.reclaimedObjects == 1 && std::ranges::equal(heap.bytecodes(method), code),
            "Bytes resembling an object handle must not create a reference");
}

void keepsNamedObjectsAndInstalledMethods() {
    Heap heap;
    const auto klass = heap.newClass("Receiver", {});
    const auto symbol = heap.internSymbol("canonical");
    const auto selector = heap.newInstance({}, 0);
    const auto formerLiteral = heap.newInstance({}, 0);
    const auto former = heap.newCompiledMethod({}, std::array{formerLiteral}, {});
    heap.installMethod(klass, selector, former);
    const auto current = heap.newCompiledMethod({}, {}, {});
    heap.installMethod(klass, selector, current);

    const auto retained = heap.collect(std::array{former});
    require(retained.reclaimedObjects == 0 && heap.literals(former)[0] == formerLiteral,
            "An explicit root must keep a replaced method and its literals alive");

    const auto reclaimed = heap.collect();
    require(reclaimed.reclaimedObjects == 2 && heap.lookupMethod(klass, selector) == current &&
            heap.isCompiledMethod(current) && heap.classOf(selector) == Oop{},
            "The class must retain the installed method and selector after its former method is reclaimed");
    require(heap.findClass("Receiver") == klass && heap.findSymbol("canonical") == symbol &&
            heap.stringValue(symbol) == "canonical", "Named classes and interned symbols must remain available");
}

void removesMethodsOwnedByReclaimedObjects() {
    Heap heap;
    const auto owner = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto method = heap.newCompiledMethod({}, {}, {});
    heap.installMethod(owner, selector, method);

    const auto stats = heap.collect();

    require(stats.reclaimedObjects == 3 && !heap.lookupMethod(owner, selector),
            "A dead method table owner must not retain its selector or method");
    require(heap.collect().reclaimedObjects == 0, "Repeated collection must ignore dead method table owners");
}

void countsReclaimedWriteBufferPayload() {
    Heap heap;
    const auto filled = heap.newByteWriteBuffer({}, {});
    const auto empty = heap.newByteWriteBuffer({}, {});
    constexpr std::size_t byteCount = 128;
    for (std::size_t index = 0; index < byteCount; ++index) {
        heap.appendByte(filled, std::byte{0x78});
    }

    const auto filledStats = heap.collect(std::array{empty});
    const auto emptyStats = heap.collect();

    require(filledStats.reclaimedObjects == 1 && emptyStats.reclaimedObjects == 1 &&
            filledStats.reclaimedBytes >= emptyStats.reclaimedBytes + byteCount,
            "Collection must account for a reclaimed buffer's native payload");
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"setsBootstrapClass", setsBootstrapClass},
        TestCase{"clearsClassReference", clearsClassReference},
        TestCase{"readsBooleanPayloads", readsBooleanPayloads},
        TestCase{"registersClassesAndLooksUpInheritedMethods", registersClassesAndLooksUpInheritedMethods},
        TestCase{"skipsEmptyGlobalDictionarySlots", skipsEmptyGlobalDictionarySlots},
        TestCase{"enumeratesLocalMethodSource", enumeratesLocalMethodSource},
        TestCase{"rejectsInvalidClassDefinitions", rejectsInvalidClassDefinitions},
        TestCase{"initializesInstanceFields", initializesInstanceFields},
        TestCase{"rejectsOversizedInstances", rejectsOversizedInstances},
        TestCase{"checksHeapObjectSizeLimits", checksHeapObjectSizeLimits},
        TestCase{"rejectsInvalidObjectHandles", rejectsInvalidObjectHandles},
        TestCase{"storesSmallIntegerWithClass", storesSmallIntegerWithClass},
        TestCase{"checksSmallIntegerSizeLimits", checksSmallIntegerSizeLimits},
        TestCase{"recognizesSmallIntegerFormat", recognizesSmallIntegerFormat},
        TestCase{"copiesStringPayloadAndKeepsClass", copiesStringPayloadAndKeepsClass},
        TestCase{"storesLengthDelimitedStrings", storesLengthDelimitedStrings},
        TestCase{"internsSymbolsBySpelling", internsSymbolsBySpelling},
        TestCase{"copiesByteWriteBufferContents", copiesByteWriteBufferContents},
        TestCase{"rejectsMismatchedObjectFormats", rejectsMismatchedObjectFormats},
        TestCase{"storesCompiledMethodPayload", storesCompiledMethodPayload},
        TestCase{"defaultsToTheRegisteredCompiledMethodClass", defaultsToTheRegisteredCompiledMethodClass},
        TestCase{"allowsEmptyMethodPayload", allowsEmptyMethodPayload},
        TestCase{"keepsPayloadViewsValidAsHeapGrows", keepsPayloadViewsValidAsHeapGrows},
        TestCase{"collectsUnreachableCyclesAndPreservesRootedIdentity", collectsUnreachableCyclesAndPreservesRootedIdentity},
        TestCase{"defersAutomaticCollectionAndHonorsNativeRootScopes", defersAutomaticCollectionAndHonorsNativeRootScopes},
        TestCase{"tracesCompiledMethodLiteralsAndWriteBufferClass", tracesCompiledMethodLiteralsAndWriteBufferClass},
        TestCase{"ignoresHandlesInBytePayloads", ignoresHandlesInBytePayloads},
        TestCase{"keepsNamedObjectsAndInstalledMethods", keepsNamedObjectsAndInstalledMethods},
        TestCase{"removesMethodsOwnedByReclaimedObjects", removesMethodsOwnedByReclaimedObjects},
        TestCase{"countsReclaimedWriteBufferPayload", countsReclaimedWriteBufferPayload},
    };
    return st80::test::runTests(argc, argv, cases);
}
