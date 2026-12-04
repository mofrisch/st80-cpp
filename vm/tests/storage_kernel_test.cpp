#include "bootstrap.hpp"
#include "interpreter_test_support.hpp"
#include "primitives.hpp"
#include "test_runner.hpp"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using st80::Heap;
using st80::IndexingKind;
using st80::Oop;
using st80::Primitive;

Oop send(Heap& heap, Oop receiver, std::string_view selector,
         std::initializer_list<Oop> arguments = {}) {
    std::vector<Oop> literals{receiver};
    literals.insert(literals.end(), arguments.begin(), arguments.end());
    const auto selectorIndex = literals.size();
    literals.push_back(heap.internSymbol(selector));
    std::vector<std::byte> code;
    for (std::size_t index = 0; index < selectorIndex; ++index) {
        code.push_back(st80::test::literalAt(index));
    }
    code.push_back(static_cast<std::byte>(st80::Opcode::extendedSend));
    code.push_back(static_cast<std::byte>((arguments.size() << 5) | selectorIndex));
    code.push_back(st80::test::returnTop);
    return st80::executeMethod(heap, heap.newCompiledMethod({}, literals, code));
}

void constructsAndUpdatesArraysThroughSmalltalk() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto arrayClass = heap.findClass("Array").value();
    const auto zero = heap.newSmallInteger(objects.smallIntegerClass, 0);
    const auto one = heap.newSmallInteger(objects.smallIntegerClass, 1);
    const auto two = heap.newSmallInteger(objects.smallIntegerClass, 2);
    const auto three = heap.newSmallInteger(objects.smallIntegerClass, 3);

    const auto empty = send(heap, arrayClass, "new");
    const auto explicitlyEmpty = send(heap, arrayClass, "new:", {zero});
    const auto array = send(heap, arrayClass, "new:", {two});
    if (heap.classOf(array) != arrayClass || heap.smallIntegerValue(send(heap, empty, "size")) != 0 ||
        heap.smallIntegerValue(send(heap, explicitlyEmpty, "size")) != 0 ||
        heap.smallIntegerValue(send(heap, array, "size")) != 2 ||
        send(heap, array, "at:", {one}) != objects.nilObject || send(heap, array, "at:", {two}) != objects.nilObject) {
        throw std::runtime_error("Array creation must initialize exactly the indexed slots to nil");
    }
    if (send(heap, array, "at:put:", {two, objects.trueObject}) != objects.trueObject ||
        send(heap, array, "basicAt:", {two}) != objects.trueObject || send(heap, array, "asArray") != array) {
        throw std::runtime_error("Array updates must preserve stored identity");
    }

    const auto singleton = send(heap, arrayClass, "with:", {objects.falseObject});
    const auto pair = send(heap, arrayClass, "with:with:", {objects.trueObject, objects.falseObject});
    const auto triple = send(heap, arrayClass, "with:with:with:", {one, two, three});
    const auto filled = send(heap, arrayClass, "new:withAll:", {two, objects.trueObject});
    if (send(heap, singleton, "at:", {one}) != objects.falseObject ||
        send(heap, pair, "at:", {one}) != objects.trueObject || send(heap, pair, "at:", {two}) != objects.falseObject ||
        send(heap, triple, "at:", {one}) != one || send(heap, triple, "at:", {two}) != two ||
        send(heap, triple, "at:", {three}) != three || send(heap, filled, "at:", {one}) != objects.trueObject ||
        send(heap, filled, "at:", {two}) != objects.trueObject) {
        throw std::runtime_error("Array constructor arguments must retain their order and identities");
    }

    const auto plain = send(heap, objects.objectClass, "new");
    if (heap.classOf(plain) != objects.objectClass || heap.smallIntegerValue(send(heap, plain, "size")) != 0) {
        throw std::runtime_error("Behavior new must allocate fixed objects, whose indexed size is zero");
    }
    const auto maximumLength = heap.newSmallInteger(objects.smallIntegerClass, 65534);
    const auto maximum = send(heap, arrayClass, "new:", {maximumLength});
    if (heap.smallIntegerValue(send(heap, maximum, "size")) != 65534 ||
        send(heap, maximum, "at:", {maximumLength}) != objects.nilObject ||
        send(heap, maximum, "at:put:", {maximumLength, objects.trueObject}) != objects.trueObject ||
        send(heap, maximum, "at:", {maximumLength}) != objects.trueObject) {
        throw std::runtime_error("The largest supported Array must expose its last one-based index");
    }
    const auto printable = send(heap, arrayClass, "with:with:with:", {heap.internSymbol("one"), one, objects.nilObject});
    if (heap.stringValue(send(heap, printable, "printString")) != "(one 1 nil )" ||
        heap.stringValue(send(heap, empty, "printString")) != "()") {
        throw std::runtime_error("Array printing must use each element's printString in parentheses");
    }
}

void accessesInheritedFieldsAndIndexedFieldsIndependently() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto base = heap.newClass("StorageBase", objects.classClass, objects.objectClass);
    heap.setClassLayout(base, std::array<std::string_view, 1>{"baseSlot"}, IndexingKind::pointers);
    const auto subclass = heap.newClass("StorageChild", objects.classClass, base);
    heap.setClassLayout(subclass, std::array<std::string_view, 1>{"childSlot"});
    const auto child = heap.instantiate(subclass, 2).value();
    const auto names = heap.instanceVariableNames(subclass);
    if (names.size() != 2 || names[0] != "baseSlot" || names[1] != "childSlot" || heap.indexedSize(child) != 2) {
        throw std::runtime_error("Subclass layout must inherit fixed and indexed fields");
    }

    const auto one = heap.newSmallInteger(objects.smallIntegerClass, 1);
    const auto two = heap.newSmallInteger(objects.smallIntegerClass, 2);
    const auto three = heap.newSmallInteger(objects.smallIntegerClass, 3);
    const auto four = heap.newSmallInteger(objects.smallIntegerClass, 4);
    if (send(heap, child, "instVarAt:", {one}) != objects.nilObject ||
        send(heap, child, "instVarAt:put:", {one, objects.trueObject}) != objects.trueObject ||
        send(heap, child, "instVarAt:put:", {two, objects.falseObject}) != objects.falseObject ||
        send(heap, child, "basicAt:put:", {one, three}) != three ||
        send(heap, child, "instVarAt:put:", {four, four}) != four) {
        throw std::runtime_error("Instance and indexed field stores must return their arguments");
    }
    if (send(heap, child, "instVarAt:", {one}) != objects.trueObject ||
        send(heap, child, "instVarAt:", {two}) != objects.falseObject ||
        send(heap, child, "instVarAt:", {three}) != three || send(heap, child, "basicAt:", {two}) != four) {
        throw std::runtime_error("Indexed access must skip fixed fields and reflective access must include them");
    }
}

void storesBytesWordsAndStringCharacters() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto one = heap.newSmallInteger(objects.smallIntegerClass, 1);
    const auto byte = heap.newSmallInteger(objects.smallIntegerClass, 255);
    const auto word = heap.newSmallInteger(objects.smallIntegerClass, 65535);
    const auto byteArray = send(heap, heap.findClass("ByteArray").value(), "new:", {one});
    // DisplayBitmap inherits Bitmap's word layout from its Smalltalk declaration.
    const auto wordArray = send(heap, heap.findClass("DisplayBitmap").value(), "new:", {one});
    if (heap.smallIntegerValue(send(heap, byteArray, "at:", {one})) != 0 ||
        send(heap, byteArray, "at:put:", {one, byte}) != byte ||
        heap.smallIntegerValue(send(heap, byteArray, "at:", {one})) != 255 ||
        send(heap, byteArray, "asByteArray") != byteArray ||
        heap.smallIntegerValue(send(heap, wordArray, "at:", {one})) != 0 ||
        send(heap, wordArray, "at:put:", {one, word}) != word ||
        heap.smallIntegerValue(send(heap, wordArray, "at:", {one})) != 65535 ||
        heap.smallIntegerValue(send(heap, wordArray, "size")) != 1) {
        throw std::runtime_error("Byte and word storage must zero-fill and preserve unsigned elements at their full width");
    }

    const auto string = send(heap, objects.stringClass, "new:", {one});
    const auto character = heap.characterObject('x').value();
    if (heap.stringValue(string) != std::string_view{"\0", 1} ||
        send(heap, string, "at:put:", {one, character}) != character ||
        send(heap, string, "at:", {one}) != character || send(heap, string, "basicAt:", {one}) != character ||
        heap.stringValue(string) != "x" || heap.smallIntegerValue(send(heap, string, "instVarAt:", {one})) != 'x') {
        throw std::runtime_error("String stores must preserve canonical Characters and their underlying bytes");
    }
    const auto stream = send(heap, heap.findClass("WriteStream").value(), "on:", {string});
    const auto newline = heap.newSmallInteger(objects.smallIntegerClass, 10);
    if (send(heap, stream, "nextPutByte:", {byte}) != byte || send(heap, stream, "nextPutByte:", {newline}) != newline ||
        heap.stringValue(send(heap, stream, "contents")) != std::string_view{"\xff\n", 2}) {
        throw std::runtime_error("String-backed WriteStream must accept unsigned bytes, including values above 127");
    }
}

void rejectsInvalidAllocationAndStorageOperations() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = [&](std::int64_t value) { return heap.newSmallInteger(objects.smallIntegerClass, value); };
    const auto zero = integer(0);
    const auto one = integer(1);
    const auto two = integer(2);
    const auto negative = integer(-1);
    const auto oversizedByte = integer(256);
    const auto oversizedWord = integer(65536);
    const auto oversizedArray = integer(65535);
    const auto arrayClass = heap.findClass("Array").value();
    const auto array = heap.instantiate(arrayClass, 1).value();
    const auto bytes = heap.instantiate(heap.findClass("ByteArray").value(), 1).value();
    const auto words = heap.instantiate(heap.findClass("Bitmap").value(), 1).value();
    const auto string = heap.newString(objects.stringClass, "a");
    const auto symbol = heap.internSymbol("a");
    const auto symbolClass = heap.classOf(symbol);
    const auto uninternedSymbol = heap.newString(symbolClass, "a");
    const auto character = heap.characterObject('b').value();
    const auto bareCharacter = heap.newInstance(heap.findClass("Character").value(), 0);
    const auto declined = [&](Primitive primitive, Oop receiver,
                              std::initializer_list<Oop> arguments = {}, bool readOnly = false) {
        if (st80::tryPrimitive(heap, readOnly ? nullptr : &heap, primitive, receiver, arguments)) {
            throw std::runtime_error("Invalid allocation or storage operation succeeded");
        }
    };

    declined(Primitive::basicNew, arrayClass);
    declined(Primitive::basicNew, objects.objectClass, {one});
    declined(Primitive::basicNew, objects.nilObject);
    declined(Primitive::basicNew, objects.objectClass, {}, true);
    declined(Primitive::basicNewWithSize, objects.objectClass, {one});
    declined(Primitive::basicNewWithSize, arrayClass);
    declined(Primitive::basicNewWithSize, arrayClass, {objects.nilObject});
    declined(Primitive::basicNewWithSize, arrayClass, {negative});
    declined(Primitive::basicNewWithSize, arrayClass, {oversizedArray});
    for (const auto* name : {"SmallInteger", "Character", "True", "False", "UndefinedObject", "Metaclass", "Class",
                             "BlockContext", "MethodContext", "ByteWriteBuffer"}) {
        declined(Primitive::basicNew, heap.findClass(name).value());
    }
    for (const auto* name : {"Symbol", "CompiledMethod"}) {
        declined(Primitive::basicNewWithSize, heap.findClass(name).value(), {one});
    }

    declined(Primitive::basicAt, array);
    declined(Primitive::basicAt, array, {zero});
    declined(Primitive::basicAt, array, {objects.nilObject});
    declined(Primitive::basicAt, array, {two});
    declined(Primitive::basicAt, bytes, {two});
    declined(Primitive::basicAt, {}, {one});
    declined(Primitive::basicAt, bytes, {one}, true);
    declined(Primitive::basicAtPut, array, {one});
    declined(Primitive::basicAtPut, array, {one, one}, true);
    declined(Primitive::basicAtPut, array, {zero, one});
    declined(Primitive::basicAtPut, array, {two, one});
    declined(Primitive::basicAtPut, {}, {one, one});
    declined(Primitive::basicAtPut, objects.nilObject, {one, one});
    declined(Primitive::basicAtPut, bytes, {one, objects.nilObject});
    declined(Primitive::basicAtPut, bytes, {one, negative});
    declined(Primitive::basicAtPut, bytes, {one, oversizedByte});
    declined(Primitive::basicAtPut, words, {one, oversizedWord});
    declined(Primitive::objectInstVarAtPut, character, {one, zero});
    declined(Primitive::objectInstVarAtPut, symbol, {one, zero});
    declined(Primitive::objectInstVarAtPut, uninternedSymbol, {one, zero});
    declined(Primitive::size, {});

    declined(Primitive::stringAtPut, string, {one, character}, true);
    declined(Primitive::stringAtPut, string, {one});
    declined(Primitive::stringAtPut, bytes, {one, character});
    declined(Primitive::stringAtPut, string, {one, zero});
    declined(Primitive::stringAtPut, string, {one, objects.nilObject});
    declined(Primitive::stringAtPut, string, {one, Oop{}});
    declined(Primitive::stringAtPut, string, {zero, character});
    declined(Primitive::stringAtPut, string, {one, bareCharacter});
    declined(Primitive::stringAtPut, string, {two, character});
    declined(Primitive::stringAtPut, symbol, {one, character});
    if (heap.stringValue(string) != "a" || heap.stringValue(symbol) != "a" ||
        heap.stringValue(uninternedSymbol) != "a" || heap.smallIntegerValue(send(heap, symbol, "size")) != 1 ||
        heap.smallIntegerValue(send(heap, symbol, "instVarAt:", {one})) != 'a' ||
        heap.internSymbol("a") != symbol || heap.smallIntegerValue(send(heap, character, "asciiValue")) != 'b' ||
        send(heap, array, "at:", {one}) != objects.nilObject) {
        throw std::runtime_error("Failing writes must leave the receivers unchanged");
    }

    try {
        static_cast<void>(st80::tryPrimitive(heap, nullptr, Primitive::size, array, {}));
    } catch (const std::runtime_error& error) {
        if (std::string_view{error.what()} == "Indexed size requires a mutable heap") {
            return;
        }
        throw;
    }
    throw std::runtime_error("The size of an indexed object needs a SmallInteger allocation");
}

void rejectsInconsistentClassLayouts() {
    Heap heap;
    const auto base = heap.newClass("StorageBase", {});
    const auto child = heap.newClass("StorageChild", {}, base);
    heap.setClassLayout(base, std::array<std::string_view, 1>{"aSlot"}, IndexingKind::pointers);
    const auto rejected = [&](Oop klass, std::span<const std::string_view> names,
                              std::optional<IndexingKind> indexing = std::nullopt) {
        try {
            heap.setClassLayout(klass, names, indexing);
        } catch (const std::invalid_argument&) {
            return;
        }
        throw std::runtime_error("Invalid class layout was installed");
    };
    rejected(base, {});
    rejected(child, {}, IndexingKind::bytes);
    rejected(child, std::array<std::string_view, 1>{"aSlot"});
    rejected(child, std::array<std::string_view, 1>{""});
    const auto noSuperclass = heap.newClass("StorageRoot", {});
    rejected(noSuperclass, std::array<std::string_view, 1>{"aSlot"}, IndexingKind::words);
    rejected(noSuperclass, std::vector<std::string_view>(65535, "aSlot"));

    const auto bytes = heap.newClass("StorageBytes", {}, noSuperclass);
    heap.setClassLayout(bytes, {}, IndexingKind::bytes);
    const auto byteArray = heap.instantiate(bytes, 1).value();
    if (heap.isString(byteArray) || heap.indexedSize(byteArray) != 1) {
        throw std::runtime_error("Raw bytes must work without bootstrapping String");
    }
}

void limitsBecomeToOrdinaryPointerIndexedObjects() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto arrayClass = heap.findClass("Array").value();
    const auto one = heap.newSmallInteger(objects.smallIntegerClass, 1);
    const auto first = send(heap, arrayClass, "with:", {objects.trueObject});
    const auto second = send(heap, arrayClass, "with:", {objects.falseObject});
    const auto context = send(heap, heap.findClass("MethodContext").value(), "new:", {one});
    const auto rejects = [&](Heap* mutableHeap, Oop receiver, std::initializer_list<Oop> arguments) {
        if (st80::tryPrimitive(heap, mutableHeap, Primitive::become, receiver, arguments)) {
            throw std::runtime_error("Become must reject invalid receivers and arguments");
        }
    };
    rejects(&heap, first, {});
    rejects(nullptr, first, {second});
    rejects(&heap, {}, {second});
    rejects(&heap, first, {Oop{}});
    rejects(&heap, objects.nilObject, {second});
    rejects(&heap, first, {objects.nilObject});
    rejects(&heap, context, {second});
    rejects(&heap, first, {context});

    if (send(heap, first, "at:", {one}) != objects.trueObject || send(heap, second, "at:", {one}) != objects.falseObject ||
        send(heap, first, "become:", {second}) != first || send(heap, first, "at:", {one}) != objects.falseObject ||
        send(heap, second, "at:", {one}) != objects.trueObject) {
        throw std::runtime_error("Become must exchange payloads without replacing existing references");
    }
}

void reportsStoragePrimitiveFailureThroughSmalltalk() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto arrayClass = heap.findClass("Array").value();
    const auto one = heap.newSmallInteger(objects.smallIntegerClass, 1);
    const auto empty = send(heap, arrayClass, "new");
    const auto symbol = heap.internSymbol("immutable");
    const auto character = heap.characterObject('x').value();
    const auto rejects = [&](Oop receiver, std::string_view selector, std::initializer_list<Oop> arguments) {
        try {
            static_cast<void>(send(heap, receiver, selector, arguments));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == "Primitive failed") {
                return;
            }
            throw;
        }
        throw std::runtime_error("Expected a storage primitive failure");
    };
    rejects(arrayClass, "basicNew", {});
    rejects(objects.objectClass, "basicNew:", {one});
    rejects(empty, "at:", {one});
    rejects(empty, "at:put:", {one, character});
    rejects(character, "instVarAt:put:", {one, one});
    rejects(symbol, "basicAt:", {objects.nilObject});
    rejects(symbol, "at:put:", {one, character});
    if (heap.internSymbol("immutable") != symbol || heap.stringValue(symbol) != "immutable") {
        throw std::runtime_error("Failed Symbol writes must preserve interned contents");
    }
}

void addsAndRemovesLinksInOrder() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto list = send(heap, heap.findClass("LinkedList").value(), "new");
    const auto linkClass = heap.findClass("Link").value();
    const auto head = send(heap, linkClass, "new");
    const auto middle = send(heap, linkClass, "new");
    const auto tail = send(heap, linkClass, "new");
    const auto zero = heap.newSmallInteger(objects.smallIntegerClass, 0);
    const auto one = heap.newSmallInteger(objects.smallIntegerClass, 1);
    const auto two = heap.newSmallInteger(objects.smallIntegerClass, 2);
    const auto five = heap.newSmallInteger(objects.smallIntegerClass, 5);
    const auto rejects = [&](std::string_view selector, std::initializer_list<Oop> arguments,
                             std::string_view expected) {
        try {
            static_cast<void>(send(heap, list, selector, arguments));
        } catch (const std::runtime_error& error) {
            if (error.what() == expected) {
                return;
            }
            throw;
        }
        throw std::runtime_error("Expected a LinkedList error");
    };

    if (send(heap, list, "isEmpty") != objects.trueObject || heap.smallIntegerValue(send(heap, list, "size")) != 0) {
        throw std::runtime_error("LinkedList should start empty");
    }
    rejects("first", {}, "This collection is empty");
    rejects("last", {}, "This collection is empty");
    rejects("removeFirst", {}, "This collection is empty");
    rejects("removeLast", {}, "This collection is empty");
    rejects("add:", {objects.nilObject}, "Expected a Link");

    if (send(heap, list, "add:", {middle}) != middle || send(heap, list, "addFirst:", {head}) != head ||
        send(heap, list, "addLast:", {tail}) != tail || send(heap, list, "first") != head ||
        send(heap, list, "last") != tail || heap.smallIntegerValue(send(heap, list, "size")) != 3 ||
        send(heap, list, "at:", {two}) != middle) {
        throw std::runtime_error("LinkedList must retain the order of its appended and prepended links");
    }
    rejects("addFirst:", {tail}, "The link is already in the list");
    rejects("addLast:", {head}, "The link already has a successor");
    rejects("at:", {zero}, "LinkedList index out of bounds");
    rejects("at:", {objects.nilObject}, "LinkedList index out of bounds");
    rejects("at:", {five}, "LinkedList index out of bounds");
    rejects("at:put:", {one, tail}, "This class does not implement that message");

    if (send(heap, list, "removeLast") != tail || send(heap, list, "last") != middle ||
        send(heap, middle, "nextLink") != objects.nilObject || send(heap, list, "removeFirst") != head ||
        send(heap, head, "nextLink") != objects.nilObject || send(heap, list, "removeFirst") != middle ||
        send(heap, list, "isEmpty") != objects.trueObject || send(heap, list, "addFirst:", {head}) != head ||
        send(heap, list, "removeLast") != head || send(heap, list, "isEmpty") != objects.trueObject) {
        throw std::runtime_error("Removing links must disconnect them and maintain both endpoints");
    }
}

void protectsCanonicalCharactersFromBytecodeStores() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto receiver = heap.characterObject('x').value();
    const auto stored = heap.newSmallInteger(objects.smallIntegerClass, 'y');
    const auto selector = heap.internSymbol("attemptFieldStore");
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, st80::test::sendUnaryAndReturn);
    constexpr auto pushValue = st80::test::literalAt(0);
    constexpr auto returnReceiver = static_cast<std::byte>(st80::Opcode::returnReceiver);
    constexpr auto compactStore = static_cast<std::byte>(st80::Opcode::storeAndPopField);
    constexpr auto extendedStore = static_cast<std::byte>(st80::Opcode::extendedStore);
    constexpr auto extendedStoreAndPop = static_cast<std::byte>(st80::Opcode::extendedStoreAndPop);
    const std::array code{
        std::vector{pushValue, compactStore, returnReceiver},
        std::vector{pushValue, extendedStore, std::byte{0}, returnReceiver},
        std::vector{pushValue, extendedStoreAndPop, std::byte{0}, returnReceiver},
    };
    for (const auto& bytecodes : code) {
        const auto method = heap.newCompiledMethod({}, std::array{stored}, bytecodes);
        heap.installMethod(heap.classOf(receiver), selector, method);
        try {
            static_cast<void>(st80::executeMethod(heap, caller));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == "StoreField requires a mutable receiver") {
                continue;
            }
            throw;
        }
        throw std::runtime_error("A receiver field bytecode changed a canonical Character");
    }
    if (heap.smallIntegerValue(send(heap, receiver, "asciiValue")) != 'x') {
        throw std::runtime_error("Bytecode store attempts must leave canonical Characters unchanged");
    }
}

void streamsBitmapWordsInHighByteFirstOrder() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = [&](std::int64_t value) { return heap.newSmallInteger(objects.smallIntegerClass, value); };
    const auto zero = integer(0);
    const auto one = integer(1);
    const auto two = integer(2);
    const auto four = integer(4);
    const auto bitmapClass = heap.findClass("Bitmap").value();
    const auto bitmap = send(heap, bitmapClass, "new:", {two});
    const auto empty = send(heap, bitmapClass, "new");
    if (heap.smallIntegerValue(send(heap, empty, "countBits")) != 0 ||
        heap.smallIntegerValue(send(heap, bitmap, "countBits")) != 0) {
        throw std::runtime_error("Fresh bitmaps must have no set bits");
    }

    const auto bytesClass = heap.findClass("ByteArray").value();
    const auto bytes = send(heap, bytesClass, "new:", {four});
    const std::array expectedBytes{0x81, 0x01, 0xff, 0xff};
    for (std::size_t index = 0; index < expectedBytes.size(); ++index) {
        static_cast<void>(send(heap, bytes, "at:put:", {integer(static_cast<std::int64_t>(index) + 1),
                                                        integer(expectedBytes[index])}));
    }
    const auto readStream = send(heap, heap.findClass("ReadStream").value(), "on:", {bytes});
    if (send(heap, bitmap, "fromByteStream:", {readStream}) != bitmap ||
        !heap.asBoolean(send(heap, readStream, "atEnd")).value() ||
        heap.smallIntegerValue(send(heap, bitmap, "at:", {one})) != 0x8101 ||
        heap.smallIntegerValue(send(heap, bitmap, "at:", {two})) != 0xffff ||
        heap.smallIntegerValue(send(heap, bitmap, "countBits")) != 19) {
        throw std::runtime_error("Bitmap must read big-endian words and count all one bits");
    }

    const auto outputBytes = send(heap, bytesClass, "new:", {zero});
    const auto writeStream = send(heap, heap.findClass("WriteStream").value(), "on:", {outputBytes});
    if (send(heap, bitmap, "toStream:", {writeStream}) != bitmap) {
        throw std::runtime_error("Bitmap writing must return the receiver");
    }
    const auto written = send(heap, writeStream, "contents");
    if (heap.classOf(written) != bytesClass || heap.smallIntegerValue(send(heap, written, "size")) != 4) {
        throw std::runtime_error("Bitmap writing must emit exactly two bytes per word");
    }
    for (std::size_t index = 0; index < expectedBytes.size(); ++index) {
        if (heap.smallIntegerValue(send(heap, written, "at:", {integer(static_cast<std::int64_t>(index) + 1)})) !=
            expectedBytes[index]) {
            throw std::runtime_error("Bitmap must write big-endian words");
        }
    }
}

void accessesAndCopiesRunEncodedText() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = [&](std::int64_t value) { return heap.newSmallInteger(objects.smallIntegerClass, value); };
    const auto zero = integer(0);
    const auto one = integer(1);
    const auto two = integer(2);
    const auto three = integer(3);
    const auto four = integer(4);
    const auto five = integer(5);
    const auto six = integer(6);
    const auto arrayClass = heap.findClass("Array").value();
    const auto runsClass = heap.findClass("RunArray").value();
    const auto textClass = heap.findClass("Text").value();
    const auto lengths = send(heap, arrayClass, "with:with:", {three, two});
    const auto emphases = send(heap, arrayClass, "with:with:", {one, two});
    const auto runs = send(heap, runsClass, "runs:values:", {lengths, emphases});
    if (send(heap, runs, "runs") != lengths || send(heap, runs, "values") != emphases ||
        heap.smallIntegerValue(send(heap, runs, "size")) != 5 || send(heap, runs, "at:", {three}) != one ||
        send(heap, runs, "at:", {four}) != two ||
        heap.smallIntegerValue(send(heap, runs, "runLengthAt:", {two})) != 2 ||
        heap.smallIntegerValue(send(heap, runs, "runLengthAt:", {five})) != 1) {
        throw std::runtime_error("RunArray must map element indexes to the corresponding runs and remaining lengths");
    }

    const auto string = heap.newString(objects.stringClass, "abcde");
    const auto text = send(heap, textClass, "string:runs:", {string, runs});
    const auto copy = send(heap, text, "copyFrom:to:", {two, four});
    const auto clampedCopy = send(heap, text, "copyFrom:to:", {four, six});
    const auto nullText = send(heap, text, "copyFrom:to:", {two, one});
    if (send(heap, text, "string") != string || send(heap, text, "asString") != string ||
        send(heap, text, "asText") != text || send(heap, text, "runs") != runs ||
        heap.smallIntegerValue(send(heap, text, "size")) != 5 || send(heap, text, "emphasisAt:", {four}) != two ||
        heap.stringValue(send(heap, copy, "asString")) != "bcd" || send(heap, copy, "emphasisAt:", {two}) != one ||
        send(heap, copy, "emphasisAt:", {three}) != two || heap.stringValue(send(heap, clampedCopy, "asString")) != "de" ||
        send(heap, clampedCopy, "emphasisAt:", {two}) != two ||
        heap.stringValue(send(heap, nullText, "asString")) != "" ||
        heap.smallIntegerValue(send(heap, nullText, "emphasisAt:", {one})) != 1 ||
        heap.stringValue(send(heap, copy, "printString")) != "Text for 'bcd'") {
        throw std::runtime_error("Text slices must copy their characters and only the corresponding emphasis runs");
    }

    const auto mark = heap.characterObject('!').value();
    if (send(heap, text, "at:put:", {one, mark}) != mark || send(heap, text, "at:", {one}) != mark ||
        heap.stringValue(string) != "!bcde" || heap.stringValue(send(heap, copy, "asString")) != "bcd" ||
        heap.smallIntegerValue(send(heap, send(heap, string, "asText"), "emphasisAt:", {five})) != 1 ||
        heap.smallIntegerValue(send(heap, send(heap, textClass, "new"), "size")) != 0) {
        throw std::runtime_error("Text character mutation, copying and default emphasis must work through Smalltalk sends");
    }

    const auto rejects = [&](Oop receiver, std::string_view selector, std::initializer_list<Oop> arguments,
                             std::string_view expected) {
        try {
            static_cast<void>(send(heap, receiver, selector, arguments));
        } catch (const std::runtime_error& error) {
            if (error.what() == expected) {
                return;
            }
            throw;
        }
        throw std::runtime_error("Expected a RunArray or Text error");
    };
    rejects(runs, "at:", {zero}, "RunArray index out of bounds");
    rejects(runs, "at:", {six}, "RunArray index out of bounds");
    rejects(runs, "at:", {objects.nilObject}, "RunArray index out of bounds");
    rejects(runsClass, "runs:values:", {objects.nilObject, emphases}, "Run lengths must be an Array");
    rejects(runsClass, "runs:values:", {lengths, objects.nilObject}, "Run values must be an Array");
    rejects(runsClass, "runs:values:", {lengths, send(heap, arrayClass, "new")},
            "Run lengths and values must have the same size");
    rejects(runsClass, "new:withAll:", {integer(-1), one}, "Run lengths must be positive integers");
    rejects(runsClass, "new:withAll:", {objects.nilObject, one}, "Run lengths must be positive integers");
    rejects(textClass, "string:runs:", {objects.nilObject, runs}, "Expected a String");
    rejects(textClass, "string:runs:", {string, objects.nilObject}, "Expected a RunArray");
    rejects(textClass, "string:runs:", {heap.newString(objects.stringClass, ""), runs},
            "String and emphasis must have the same size");
}

void initializesProcessAndSemaphoreSlotsInBlueBookOrder() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = [&](std::int64_t value) { return heap.newSmallInteger(objects.smallIntegerClass, value); };
    const auto one = integer(1);
    const auto two = integer(2);
    const auto three = integer(3);
    const auto four = integer(4);
    const auto processClass = heap.findClass("Process").value();
    const auto semaphoreClass = heap.findClass("Semaphore").value();
    const auto methodContext = send(heap, heap.findClass("MethodContext").value(), "new:", {two});
    const auto blockContext = send(heap, heap.findClass("BlockContext").value(), "new:", {one});
    const auto process = send(heap, processClass, "forContext:priority:", {methodContext, two});
    if (send(heap, process, "instVarAt:", {one}) != objects.nilObject ||
        send(heap, process, "instVarAt:", {two}) != methodContext || send(heap, process, "suspendedContext") != methodContext ||
        send(heap, process, "instVarAt:", {three}) != two || send(heap, process, "priority") != two ||
        send(heap, process, "instVarAt:", {four}) != objects.nilObject || send(heap, process, "suspendingList") != objects.nilObject ||
        heap.stringValue(send(heap, process, "printString")) != "a Process in a MethodContext") {
        throw std::runtime_error("Process must preserve the inherited Link slot and its suspended context, priority and list");
    }
    if (send(heap, process, "priority:", {three}) != process || send(heap, process, "priority") != three ||
        send(heap, process, "suspendedContext:", {blockContext}) != process ||
        send(heap, process, "suspendedContext") != blockContext ||
        send(heap, process, "suspendedContext:", {objects.nilObject}) != process ||
        send(heap, process, "suspendedContext") != objects.nilObject) {
        throw std::runtime_error("Process must support replacing and clearing its suspended state");
    }

    const auto semaphore = send(heap, semaphoreClass, "new");
    const auto mutex = send(heap, semaphoreClass, "forMutualExclusion");
    if (send(heap, semaphore, "isEmpty") != objects.trueObject || send(heap, mutex, "isEmpty") != objects.trueObject ||
        heap.smallIntegerValue(send(heap, semaphore, "instVarAt:", {three})) != 0 ||
        heap.smallIntegerValue(send(heap, mutex, "instVarAt:", {three})) != 1) {
        throw std::runtime_error("Semaphore must initialize a separate waiting list and excess signal count");
    }
    static_cast<void>(send(heap, mutex, "addLast:", {process}));
    static_cast<void>(send(heap, process, "instVarAt:put:", {four, mutex}));
    if (send(heap, mutex, "initSignals") != mutex || heap.smallIntegerValue(send(heap, mutex, "instVarAt:", {three})) != 0 ||
        send(heap, mutex, "first") != process || send(heap, process, "suspendingList") != mutex ||
        send(heap, mutex, "removeFirst") != process || send(heap, process, "offList") != process ||
        send(heap, process, "suspendingList") != objects.nilObject) {
        throw std::runtime_error("Resetting a Semaphore's signals must preserve its linked list and the Process backpointer");
    }

    const auto rejects = [&](std::string_view selector, Oop value, std::string_view expected) {
        try {
            static_cast<void>(send(heap, process, selector, {value}));
        } catch (const std::runtime_error& error) {
            if (error.what() == expected) {
                return;
            }
            throw;
        }
        throw std::runtime_error("Expected a Process metadata error");
    };
    rejects("suspendedContext:", one, "Expected a context or nil");
    rejects("priority:", integer(0), "Process priority must be a positive integer");
    rejects("priority:", objects.nilObject, "Process priority must be a positive integer");
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"constructsAndUpdatesArraysThroughSmalltalk", constructsAndUpdatesArraysThroughSmalltalk},
        TestCase{"accessesInheritedFieldsAndIndexedFieldsIndependently", accessesInheritedFieldsAndIndexedFieldsIndependently},
        TestCase{"storesBytesWordsAndStringCharacters", storesBytesWordsAndStringCharacters},
        TestCase{"rejectsInvalidAllocationAndStorageOperations", rejectsInvalidAllocationAndStorageOperations},
        TestCase{"rejectsInconsistentClassLayouts", rejectsInconsistentClassLayouts},
        TestCase{"limitsBecomeToOrdinaryPointerIndexedObjects", limitsBecomeToOrdinaryPointerIndexedObjects},
        TestCase{"reportsStoragePrimitiveFailureThroughSmalltalk", reportsStoragePrimitiveFailureThroughSmalltalk},
        TestCase{"addsAndRemovesLinksInOrder", addsAndRemovesLinksInOrder},
        TestCase{"protectsCanonicalCharactersFromBytecodeStores", protectsCanonicalCharactersFromBytecodeStores},
        TestCase{"streamsBitmapWordsInHighByteFirstOrder", streamsBitmapWordsInHighByteFirstOrder},
        TestCase{"accessesAndCopiesRunEncodedText", accessesAndCopiesRunEncodedText},
        TestCase{"initializesProcessAndSemaphoreSlotsInBlueBookOrder", initializesProcessAndSemaphoreSlotsInBlueBookOrder},
    };
    return st80::test::runTests(argc, argv, cases);
}
