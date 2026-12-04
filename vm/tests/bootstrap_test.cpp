#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter_test_support.hpp"
#include "test_runner.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using st80::Heap;
using st80::test::expectResult;
using st80::test::sendUnaryAndReturn;

void bootstrapsSmallIntegerYourself() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{integer, objects.yourselfSelector}, sendUnaryAndReturn);

    expectResult(heap, caller, integer, "42 yourself must return the original Oop");
}

void bootstrapsSmallIntegerPrimitiveMethods() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const std::array methods{
        std::pair{objects.additionSelector, 1u},
        std::pair{objects.subtractionSelector, 2u},
        std::pair{objects.lessThanSelector, 3u},
        std::pair{objects.greaterThanSelector, 4u},
        std::pair{objects.equalitySelector, 7u},
        std::pair{objects.multiplicationSelector, 9u},
        std::pair{objects.moduloSelector, 11u},
        std::pair{objects.floorDivideSelector, 12u},
        std::pair{objects.quotientSelector, 13u},
        std::pair{objects.identitySelector, 110u},
    };
    for (const auto& [selector, primitive] : methods) {
        const auto method = heap.lookupMethod(objects.smallIntegerClass, selector);
        if (!method || heap.primitiveNumber(*method) != primitive) {
            throw std::runtime_error("SmallInteger must load its primitive binding from the kernel");
        }
    }
}

void bootstrapsNamedClassHierarchy() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto metaclassClass = heap.findClass("Metaclass").value();
    constexpr std::array inheritance{
        std::pair{"Behavior", "Object"},
        std::pair{"ClassDescription", "Behavior"},
        std::pair{"Class", "ClassDescription"},
        std::pair{"Metaclass", "ClassDescription"},
        std::pair{"Magnitude", "Object"},
        std::pair{"Number", "Magnitude"},
        std::pair{"Integer", "Number"},
        std::pair{"SmallInteger", "Integer"},
        std::pair{"LargePositiveInteger", "Integer"},
        std::pair{"LookupKey", "Magnitude"},
        std::pair{"Association", "LookupKey"},
        std::pair{"True", "Boolean"},
        std::pair{"False", "Boolean"},
        std::pair{"Process", "Link"},
        std::pair{"Semaphore", "LinkedList"},
        std::pair{"SequenceableCollection", "Collection"},
        std::pair{"ArrayedCollection", "SequenceableCollection"},
        std::pair{"String", "ArrayedCollection"},
        std::pair{"Symbol", "String"},
        std::pair{"MappedCollection", "Collection"},
        std::pair{"Dictionary", "Set"},
        std::pair{"IdentityDictionary", "Dictionary"},
        std::pair{"Random", "Stream"},
        std::pair{"ReadWriteStream", "WriteStream"},
        std::pair{"ExternalStream", "ReadWriteStream"},
        std::pair{"FileStream", "ExternalStream"},
        std::pair{"FileDirectory", "Object"},
        std::pair{"CharacterScanner", "BitBlt"},
        std::pair{"Pen", "BitBlt"},
        std::pair{"DisplayBitmap", "Bitmap"},
        std::pair{"Form", "DisplayMedium"},
        std::pair{"Cursor", "Form"},
        std::pair{"OpaqueForm", "DisplayObject"},
        std::pair{"Path", "DisplayObject"},
        std::pair{"Circle", "Arc"},
    };
    for (const auto& [name, parent] : inheritance) {
        const auto klass = heap.findClass(name).value();
        const auto superclass = heap.findClass(parent).value();
        const auto meta = heap.classOf(klass);
        if (heap.superclassOf(klass) != superclass || heap.superclassOf(meta) != heap.classOf(superclass) ||
            heap.classOf(meta) != metaclassClass || heap.className(meta) != std::string{name} + " class") {
            throw std::runtime_error("Unexpected superclass or metaclass for " + std::string{name});
        }
    }
    const auto objectMetaclass = heap.classOf(objects.objectClass);
    if (heap.superclassOf(objects.objectClass) != st80::Oop{} ||
        heap.superclassOf(objectMetaclass) != objects.classClass ||
        heap.classOf(objectMetaclass) != metaclassClass ||
        heap.classOf(heap.classOf(metaclassClass)) != metaclassClass) {
        throw std::runtime_error("The roots of the class and metaclass hierarchies must match the Blue Book");
    }

    const auto objectMethod = heap.lookupMethod(objects.objectClass, objects.yourselfSelector);
    if (!objectMethod || heap.lookupMethod(objects.smallIntegerClass, objects.yourselfSelector) != objectMethod) {
        throw std::runtime_error("SmallInteger must inherit Object's yourself method");
    }
}

void protectsTheSmalltalkGlobalDuringBootstrap() {
    Heap heap;
    const auto namesake = heap.newClass("Smalltalk", {});
    const auto objects = st80::bootstrap(heap);
    const auto binding = heap.findGlobalAssociation("Smalltalk").value();
    const auto dictionary = heap.fields(binding).back();
    const auto ordinaryClassCount = std::ranges::count_if(heap.namedClasses(), [&](st80::Oop klass) {
        return !heap.className(klass).ends_with(" class");
    });

    if (heap.findClass("Smalltalk") != namesake || heap.classOf(dictionary) != heap.findClass("SystemDictionary") ||
        heap.indexedSize(dictionary) != static_cast<std::size_t>(ordinaryClassCount)) {
        throw std::runtime_error("A registered namesake must neither replace nor duplicate the system dictionary binding");
    }
    const auto lookup = st80::compileBootstrapExpression(heap, objects, "Smalltalk at: #Smalltalk");
    expectResult(heap, lookup, dictionary, "The Smalltalk global must remain self-referential");
}

void reportsTheKernelMethodWhenReloadFails() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto remove = st80::compileBootstrapExpression(heap, objects, "Smalltalk removeKey: #Smalltalk");
    static_cast<void>(st80::executeMethod(heap, remove));

    try {
        static_cast<void>(st80::bootstrap(heap));
    } catch (const std::runtime_error& error) {
        if (std::string_view{error.what()}.starts_with("Class>>subclass: name instanceVariableNames: names\n")) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Reloading the kernel without its Smalltalk binding must fail");
}

void inheritsClassSideMethodsThroughMetaclasses() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto source = "Magnitude class>>yourself ^42";
    const auto selector = st80::loadQualifiedBootstrapMethod(heap, objects, source);
    const auto method = st80::compileBootstrapExpression(heap, objects, "SmallInteger yourself");
    if (selector != objects.yourselfSelector || heap.smallIntegerValue(st80::executeMethod(heap, method)) != 42) {
        throw std::runtime_error("SmallInteger must inherit Magnitude's class-side method");
    }

    static_cast<void>(st80::loadQualifiedBootstrapMethod(heap, objects, "Integer class>>yourself ^17"));
    if (heap.smallIntegerValue(st80::executeMethod(heap, method)) != 17) {
        throw std::runtime_error("The nearer Integer metaclass must override the class-side method");
    }
}

void inheritsMagnitudeComparison() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto smallerClass = heap.newClass("SmallerMagnitude", objects.classClass, objects.magnitudeClass);
    const auto largerClass = heap.newClass("LargerMagnitude", objects.classClass, objects.magnitudeClass);
    static_cast<void>(st80::loadQualifiedBootstrapMethod(heap, objects, "SmallerMagnitude>>< other ^true"));
    static_cast<void>(st80::loadQualifiedBootstrapMethod(heap, objects, "LargerMagnitude>>< other ^false"));
    const auto smaller = heap.newInstance(smallerClass, 0);
    const auto larger = heap.newInstance(largerClass, 0);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{larger, smaller, objects.greaterThanSelector}, st80::test::sendOneAndReturn);
    expectResult(heap, caller, objects.trueObject, "Magnitude must send less-than to the comparison argument");
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"bootstrapsSmallIntegerYourself", bootstrapsSmallIntegerYourself},
        TestCase{"bootstrapsSmallIntegerPrimitiveMethods", bootstrapsSmallIntegerPrimitiveMethods},
        TestCase{"bootstrapsNamedClassHierarchy", bootstrapsNamedClassHierarchy},
        TestCase{"protectsTheSmalltalkGlobalDuringBootstrap", protectsTheSmalltalkGlobalDuringBootstrap},
        TestCase{"reportsTheKernelMethodWhenReloadFails", reportsTheKernelMethodWhenReloadFails},
        TestCase{"inheritsClassSideMethodsThroughMetaclasses", inheritsClassSideMethodsThroughMetaclasses},
        TestCase{"inheritsMagnitudeComparison", inheritsMagnitudeComparison},
    };
    return st80::test::runTests(argc, argv, cases);
}
