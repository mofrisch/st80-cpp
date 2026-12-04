#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "test_runner.hpp"

#include <array>
#include <stdexcept>
#include <string>

namespace {

using st80::Oop;

struct Kernel {
    st80::Heap heap;
    st80::BootstrapObjects objects = st80::bootstrap(heap);

    Oop evaluate(std::string_view expression) {
        return st80::executeMethod(heap, st80::compileBootstrapExpression(heap, objects, expression));
    }

    Oop probe(std::string_view body) {
        const auto method = std::string{"Object class>>kernelProbe "} + std::string{body};
        static_cast<void>(st80::loadQualifiedBootstrapMethod(heap, objects, method));
        return evaluate("Object kernelProbe");
    }
};

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void orderedCollectionsGrowAndPreserveOrder() {
    Kernel kernel;
    const auto result = kernel.probe(R"(
        | items alias removed |
        items := OrderedCollection new: 0.
        alias := items.
        items addLast: 2.
        items addFirst: 1.
        items add: 3.
        (alias size ~= 3) ifTrue: [ ^false ].
        items at: 2 put: 4.
        removed := items removeFirst.
        (removed ~= 1) ifTrue: [ ^false ].
        ^(alias first = 4) & (alias last = 3)
    )");
    require(result == kernel.objects.trueObject, "A grown collection must retain every external reference");
    const auto sorted = kernel.probe(R"(
        | items |
        items := SortedCollection new: 1.
        items add: 3.
        items add: 1.
        items add: 2.
        ^items copyFrom: 1 to: 3
    )");
    const auto resultClass = kernel.heap.findClass("SortedCollection").value();
    require(kernel.heap.classOf(sorted) == resultClass &&
            kernel.heap.smallIntegerValue(kernel.heap.fields(sorted)[3]) == 1 &&
            kernel.heap.smallIntegerValue(kernel.heap.fields(sorted)[5]) == 3,
            "A SortedCollection must insert in order and preserve its species when copied");
}

void setsAndBagsTrackOccurrences() {
    Kernel kernel;
    const auto result = kernel.probe(R"(
        | set bag |
        set := Set new: 1.
        set add: 'one'.
        set add: 'one'.
        set add: 'two'.
        (set size ~= 2) ifTrue: [ ^false ].
        set remove: 'one'.
        (set includes: 'one') ifTrue: [ ^false ].
        bag := Bag new.
        bag add: 'one' withOccurrences: 2.
        bag add: 'two'.
        (bag size ~= 3) ifTrue: [ ^false ].
        bag remove: 'one'.
        bag remove: 'two'.
        ^((bag occurrencesOf: 'one') = 1) & ((bag includes: 'two') not)
    )");
    require(result == kernel.objects.trueObject, "Set must collapse equal values and Bag must count them");
}

void dictionariesPreserveAssociationsAndKeySemantics() {
    Kernel kernel;
    const auto result = kernel.probe(R"(
        | dictionary identity association |
        dictionary := Dictionary new: 1.
        dictionary at: 'key' put: 1.
        association := dictionary associationAt: 'key'.
        dictionary at: #another put: 2.
        dictionary at: 'key' put: 3.
        (association value ~= 3) ifTrue: [ ^false ].
        ((dictionary removeKey: #another) ~= 2) ifTrue: [ ^false ].
        (dictionary includesKey: #another) ifTrue: [ ^false ].
        (((dictionary keys) includes: 'key') not) ifTrue: [ ^false ].
        identity := IdentityDictionary new.
        identity at: 'key' put: 1.
        identity at: 'key' put: 2.
        ^identity size = 2
    )");
    require(result == kernel.objects.trueObject, "Dictionary must preserve associations through growth and updates");
}

void intervalsAndMappedCollectionsUseTheirOwnIndexing() {
    Kernel kernel;
    require(kernel.heap.smallIntegerValue(kernel.evaluate("(5 to: 1 by: -2) last")) == 1,
            "A descending Interval must include the last reachable value");
    require(kernel.heap.smallIntegerValue(kernel.evaluate("(5 to: 1) size")) == 0,
            "An Interval with the wrong step direction must be empty");
    const auto result = kernel.probe(R"(
        | domain indices mapped |
        domain := Array new: 3.
        indices := Dictionary new.
        indices at: #last put: 3.
        mapped := MappedCollection collection: domain map: indices.
        mapped at: #last put: 42.
        ^(mapped at: #last) == (domain at: 3)
    )");
    require(result == kernel.objects.trueObject, "MappedCollection must update the mapped element in its domain");
}

void streamsReadPeekGrowAndRewind() {
    Kernel kernel;
    const auto result = kernel.probe(R"(
        | reader writer item |
        reader := ReadStream on: 'ab'.
        item := reader peek.
        ((reader next) ~= item) ifTrue: [ ^false ].
        ((reader next) ~= $b) ifTrue: [ ^false ].
        ((reader next) ~= nil) ifTrue: [ ^false ].
        ((reader peek) ~= nil) ifTrue: [ ^false ].
        reader reset.
        ((reader next) ~= $a) ifTrue: [ ^false ].
        writer := ReadWriteStream on: (String new: 0).
        writer nextPutAll: 'abc'.
        writer position: 1.
        ((writer peek) ~= $b) ifTrue: [ ^false ].
        ((writer next) ~= $b) ifTrue: [ ^false ].
        writer nextPut: $z.
        ^writer contents
    )");
    require(kernel.heap.stringValue(result) == "abz", "Streams must grow without losing contents and allow overwriting");
}

void objectAndBehaviorReportProtocolAndFormatObjects() {
    Kernel kernel;
    require(kernel.evaluate("Object new respondsTo: #yourself") == kernel.objects.trueObject &&
            kernel.evaluate("Object new respondsTo: #at:put:") == kernel.objects.trueObject &&
            kernel.evaluate("Object new respondsTo: #<") == kernel.objects.falseObject,
            "respondsTo: must include inherited methods and reject unsupported Symbols");
    require(kernel.heap.stringValue(kernel.evaluate("Object new printString")) == "an Object" &&
            kernel.heap.stringValue(kernel.evaluate("Set new printString")) == "a Set",
            "Object printing must select the correct article");
}

void rejectsInvalidLibraryOperations() {
    Kernel kernel;
    constexpr std::array cases{
        std::pair{"(1 to: 2 by: 0) first", "Interval step must be nonzero"},
        std::pair{"(1 to: 2) at: 3", "Interval index out of bounds"},
        std::pair{"OrderedCollection new at: 0", "Collection index out of bounds"},
        std::pair{"OrderedCollection new at: 1", "Collection index out of bounds"},
        std::pair{"Dictionary new at: #missing", "Key not found"},
        std::pair{"Dictionary new removeKey: #missing", "Key not found"},
        std::pair{"Set new remove: 1", "Element not found"},
        std::pair{"Bag new add: 1 withOccurrences: 0", "Expected a positive occurrence count"},
        std::pair{"Bag new remove: 1", "Element not found"},
        std::pair{"(ReadStream on: 'a') position: -1", "Stream position out of bounds"},
        std::pair{"(ReadStream on: 'a') position: 2", "Stream position out of bounds"},
    };
    for (const auto& [source, message] : cases) {
        try {
            static_cast<void>(kernel.evaluate(source));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == message) {
                continue;
            }
            throw;
        }
        throw std::runtime_error(std::string{"Expected failure for "} + source);
    }
}

void closuresCaptureLiveTemporariesAndSurviveTheirHome() {
    Kernel kernel;
    static_cast<void>(st80::loadQualifiedBootstrapMethod(kernel.heap, kernel.objects, R"(
        Object class>>freshCounter
            | total |
            total := 0.
            ^[ :increment | total := total + increment ]
    )"));
    const auto result = kernel.probe(R"(
        | counter other |
        counter := self freshCounter.
        other := self freshCounter.
        ((counter value: 3) ~= 3) ifTrue: [ ^false ].
        ((other value: 1) ~= 1) ifTrue: [ ^false ].
        ^(counter value: 5) = 8
    )");
    require(result == kernel.objects.trueObject, "Escaping blocks must retain per-method temporary storage");
    const auto context = kernel.probe("| value | value := 42. ^thisContext");
    const auto contextClass = kernel.heap.findClass("MethodContext").value();
    const auto slots = kernel.heap.fields(context);
    require(kernel.heap.classOf(context) == contextClass && slots[0] == kernel.objects.nilObject &&
            slots[1] == kernel.objects.nilObject && slots[5] == kernel.objects.objectClass &&
            kernel.heap.smallIntegerValue(slots[6]) == 42,
            "A returned MethodContext must keep its receiver and temporaries");
}

void blocksUnwindToAnActiveHomeAndRejectLateReturns() {
    Kernel kernel;
    const auto result = kernel.probe(R"(
        | ignored |
        ignored := [ true ifTrue: [ ^42 ] ] value.
        ^0
    )");
    require(kernel.heap.smallIntegerValue(result) == 42, "A nested non-local return must unwind every intervening send");
    static_cast<void>(kernel.probe("^[ ^1 ]"));
    try {
        static_cast<void>(kernel.evaluate("Object kernelProbe value"));
    } catch (const std::runtime_error& error) {
        require(std::string_view(error.what()) == "Cannot return from a block after its home method has returned",
                "An escaped non-local return must report the inactive home");
        return;
    }
    throw std::runtime_error("An escaped non-local return must fail");
}

void collectionsAndSortedComparatorsEvaluateBlocks() {
    Kernel kernel;
    const auto result = kernel.probe(R"(
        | matches result |
        matches := 'aba' select: [ :letter | letter = $a ].
        (matches ~= 'aa') ifTrue: [ ^false ].
        result := (1 to: 4) inject: 0 into: [ :sum :item | sum + item ].
        (result ~= 10) ifTrue: [ ^false ].
        ^((1 to: 5) detect: [ :item | item > 3 ]) = 4
    )");
    require(result == kernel.objects.trueObject, "Collection blocks must support selection, reduction and early return");
    const auto sorted = kernel.probe(R"(
        | items |
        items := SortedCollection sortBlock: [ :left :right | left >= right ].
        items add: 2.
        items add: 3.
        items add: 1.
        ^(items first = 3) & (items last = 1)
    )");
    require(sorted == kernel.objects.trueObject, "SortedCollection must use the supplied comparator block");
}

void blocksValidateArgumentCountsAndAcceptAnArray() {
    Kernel kernel;
    const auto result = kernel.probe(R"(
        | arguments block |
        arguments := Array new: 3.
        arguments at: 1 put: 10.
        arguments at: 2 put: 2.
        arguments at: 3 put: 3.
        block := [ :first :second :third | first - second * third ].
        ^(block valueWithArguments: arguments) = (block value: 10 value: 2 value: 3)
    )");
    require(result == kernel.objects.trueObject, "Block arguments must enter the temporaries in their declared order");
    require(kernel.probe("^[] value") == kernel.objects.nilObject, "An empty block must answer nil");
    try {
        static_cast<void>(kernel.probe("^[:item | item] value"));
    } catch (const std::runtime_error& error) {
        require(std::string_view(error.what()) == "Primitive failed", "Wrong block argument count must fail the primitive");
        return;
    }
    throw std::runtime_error("The VM accepted a block with the wrong argument count");
}

void readsCompiledMethodsThroughInstructionStreams() {
    Kernel kernel;
    require(kernel.evaluate("Point class soleInstance == Point") == kernel.objects.trueObject &&
            kernel.evaluate("Point class isMeta") == kernel.objects.trueObject &&
            kernel.evaluate("Point isMeta") == kernel.objects.falseObject &&
            kernel.heap.smallIntegerValue(kernel.evaluate("MethodContext instSize")) == 6,
            "Class and metaclass metadata must reflect the inherited Smalltalk layout");
    const auto result = kernel.probe(R"(
        | method scanner |
        method := thisContext method.
        scanner := InstructionStream on: method.
        ((scanner nextByte) ~= 137) ifTrue: [ ^false ].
        ((method primitive) ~= 0) ifTrue: [ ^false ].
        ((method literalAt: 1) ~= #nextByte) ifTrue: [ ^false ].
        ^(method numLiterals > 0) & (scanner pc = 2)
    )");
    require(result == kernel.objects.trueObject, "InstructionStream must scan the actual CompiledMethod bytecodes");
}

void evaluatesFullBlocksThroughTheReplCompiler() {
    Kernel kernel;
    require(kernel.heap.smallIntegerValue(kernel.evaluate("[ :x | x * 2 ] value: 21")) == 42 &&
            kernel.heap.smallIntegerValue(kernel.evaluate("false ifTrue: [ 0 ] ifFalse: [ 42 ]")) == 42 &&
            kernel.heap.smallIntegerValue(kernel.evaluate("(1 to: 5) inject: 0 into: [ :sum :n | sum + n ]")) == 15 &&
            kernel.evaluate("true ifTrue: []") == kernel.objects.nilObject,
            "The expression compiler must run binary and keyword sends with full block literals");
}

using st80::test::TestCase;

constexpr std::array cases{
    TestCase{"orderedCollectionsGrowAndPreserveOrder", orderedCollectionsGrowAndPreserveOrder},
    TestCase{"setsAndBagsTrackOccurrences", setsAndBagsTrackOccurrences},
    TestCase{"dictionariesPreserveAssociationsAndKeySemantics", dictionariesPreserveAssociationsAndKeySemantics},
    TestCase{"intervalsAndMappedCollectionsUseTheirOwnIndexing", intervalsAndMappedCollectionsUseTheirOwnIndexing},
    TestCase{"streamsReadPeekGrowAndRewind", streamsReadPeekGrowAndRewind},
    TestCase{"objectAndBehaviorReportProtocolAndFormatObjects", objectAndBehaviorReportProtocolAndFormatObjects},
    TestCase{"rejectsInvalidLibraryOperations", rejectsInvalidLibraryOperations},
    TestCase{"closuresCaptureLiveTemporariesAndSurviveTheirHome", closuresCaptureLiveTemporariesAndSurviveTheirHome},
    TestCase{"blocksUnwindToAnActiveHomeAndRejectLateReturns", blocksUnwindToAnActiveHomeAndRejectLateReturns},
    TestCase{"collectionsAndSortedComparatorsEvaluateBlocks", collectionsAndSortedComparatorsEvaluateBlocks},
    TestCase{"blocksValidateArgumentCountsAndAcceptAnArray", blocksValidateArgumentCountsAndAcceptAnArray},
    TestCase{"readsCompiledMethodsThroughInstructionStreams", readsCompiledMethodsThroughInstructionStreams},
    TestCase{"evaluatesFullBlocksThroughTheReplCompiler", evaluatesFullBlocksThroughTheReplCompiler},
};

} // namespace

int main(int argc, char* argv[]) {
    return st80::test::runTests(argc, argv, cases);
}
