#include "bootstrap.hpp"
#include "KernelMethods.hpp"
#include "bootstrap_compiler.hpp"
#include "primitives.hpp"

#include <array>
#include <span>
#include <utility>

namespace st80 {

BootstrapObjects bootstrap(Heap& heap) {
    if (!heap.specialObjects_) {
        const auto smallIntegerClass = heap.newInstance({}, 0);
        const auto undefinedObjectClass = heap.newInstance({}, 0);
        const auto trueClass = heap.newInstance({}, 0);
        const auto falseClass = heap.newInstance({}, 0);
        heap.specialObjects_ = Heap::SpecialObjects{
            .smallIntegerClass = smallIntegerClass,
            .nilObject = heap.newInstance(undefinedObjectClass, 0),
            .trueObject = heap.newBoolean(trueClass, true),
            .falseObject = heap.newBoolean(falseClass, false),
        };
    }
    const auto [smallIntegerClass, nilObject, trueObject, falseObject] = *heap.specialObjects_;

    const auto yourselfSelector = heap.newInstance({}, 0);
    const auto additionSelector = heap.newInstance({}, 0);
    const auto subtractionSelector = heap.newInstance({}, 0);
    const auto multiplicationSelector = heap.newInstance({}, 0);
    const auto equalitySelector = heap.newInstance({}, 0);
    const auto notEqualSelector = heap.newInstance({}, 0);
    const auto lessThanSelector = heap.newInstance({}, 0);
    const auto greaterThanSelector = heap.newInstance({}, 0);
    const auto lessThanOrEqualSelector = heap.newInstance({}, 0);
    const auto greaterThanOrEqualSelector = heap.newInstance({}, 0);
    const auto floorDivideSelector = heap.newInstance({}, 0);
    const auto moduloSelector = heap.newInstance({}, 0);

    const auto identitySelector = heap.newInstance({}, 0);
    const auto identityMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::objectIdentity));

    const auto terminalInputClass = heap.newInstance({}, 0);
    const auto standardInput = heap.newInstance(terminalInputClass, 0);
    const auto nextByteSelector = heap.newInstance({}, 0);
    const auto nextByteMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::nextByte));
    heap.installMethod(terminalInputClass, nextByteSelector, nextByteMethod);

    const auto stringClass = heap.newInstance({}, 0);
    heap.installMethod(stringClass, identitySelector, identityMethod);
    const auto byteAtSelector = heap.newInstance({}, 0);
    const auto byteAtMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::stringByteAt));
    heap.installMethod(stringClass, byteAtSelector, byteAtMethod);

    const auto sizeSelector = heap.newInstance({}, 0);
    const auto sizeMethod = heap.newCompiledMethod({}, {}, {}, std::to_underlying(Primitive::size));
    heap.installMethod(stringClass, sizeSelector, sizeMethod);

    const auto evaluateSelector = heap.newInstance({}, 0);
    const auto invalidExpressionClass = heap.newInstance({}, 0);
    const auto invalidExpression = heap.newInstance(invalidExpressionClass, 0);

    const auto byteWriteBufferMetaclass = heap.newInstance({}, 0);
    const auto byteWriteBufferClass = heap.newInstance(byteWriteBufferMetaclass, 1);
    heap.fields(byteWriteBufferClass).front() = stringClass;
    const auto newSelector = heap.newInstance({}, 0);
    const auto newBufferMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::byteWriteBufferNew));
    heap.installMethod(byteWriteBufferMetaclass, newSelector, newBufferMethod);

    const auto nextPutByteSelector = heap.newInstance({}, 0);
    const auto nextPutByteMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::byteWriteBufferNextPutByte));
    heap.installMethod(byteWriteBufferClass, nextPutByteSelector, nextPutByteMethod);

    const auto contentsSelector = heap.newInstance({}, 0);
    const auto contentsMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::byteWriteBufferContents));
    heap.installMethod(byteWriteBufferClass, contentsSelector, contentsMethod);

    const auto terminalOutputClass = heap.newInstance({}, 0);
    const auto standardOutput = heap.newInstance(terminalOutputClass, 0);
    const auto outputNextPutByteMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::terminalOutputNextPutByte));
    heap.installMethod(terminalOutputClass, nextPutByteSelector, outputNextPutByteMethod);

    const BootstrapObjects objects{
        .smallIntegerClass = smallIntegerClass,
        .yourselfSelector = yourselfSelector,
        .additionSelector = additionSelector,
        .subtractionSelector = subtractionSelector,
        .multiplicationSelector = multiplicationSelector,
        .nilObject = nilObject,
        .trueObject = trueObject,
        .falseObject = falseObject,
        .standardInput = standardInput,
        .nextByteSelector = nextByteSelector,
        .stringClass = stringClass,
        .byteAtSelector = byteAtSelector,
        .identitySelector = identitySelector,
        .equalitySelector = equalitySelector,
        .lessThanSelector = lessThanSelector,
        .greaterThanSelector = greaterThanSelector,
        .lessThanOrEqualSelector = lessThanOrEqualSelector,
        .greaterThanOrEqualSelector = greaterThanOrEqualSelector,
        .notEqualSelector = notEqualSelector,
        .floorDivideSelector = floorDivideSelector,
        .moduloSelector = moduloSelector,
        .byteWriteBufferClass = byteWriteBufferClass,
        .nextPutByteSelector = nextPutByteSelector,
        .contentsSelector = contentsSelector,
        .standardOutput = standardOutput,
        .sizeSelector = sizeSelector,
        .newSelector = newSelector,
        .printDigitOnSelector = heap.newInstance({}, 0),
        .printOnSelector = heap.newInstance({}, 0),
        .printNegativeOnSelector = heap.newInstance({}, 0),
        .readLineFromSelector = heap.newInstance({}, 0),
        .evaluateSelector = evaluateSelector,
        .invalidExpression = invalidExpression,
        .printStringSelector = heap.newInstance({}, 0),
        .writeStringSelector = heap.newInstance({}, 0),
        .printResultOfSelector = heap.newInstance({}, 0),
    };
    for (const auto source : smallIntegerMethods) {
        static_cast<void>(loadBootstrapMethod(heap, objects, smallIntegerClass, source));
    }
    // Lookup has no inheritance yet. Share Object's methods across the singleton classes.
    const auto yourselfMethod = heap.lookupMethod(smallIntegerClass, yourselfSelector).value();
    const std::array singletonMethods{
        std::pair{heap.classOf(trueObject), std::span<const std::string_view>{trueMethods}},
        std::pair{heap.classOf(falseObject), std::span<const std::string_view>{falseMethods}},
        std::pair{heap.classOf(nilObject), std::span<const std::string_view>{undefinedObjectMethods}},
    };
    for (const auto& [klass, methods] : singletonMethods) {
        heap.installMethod(klass, yourselfSelector, yourselfMethod);
        heap.installMethod(klass, identitySelector, identityMethod);
        heap.installMethod(klass, equalitySelector, identityMethod);
        for (const auto source : methods) {
            static_cast<void>(loadBootstrapMethod(heap, objects, klass, source));
        }
    }

    // Keep the expression compiler's bindings with this method so they survive another bootstrap.
    std::array<Oop, bootstrapExpressionBindings.size()> bindings;
    for (std::size_t index = 0; index < bindings.size(); ++index) {
        bindings[index] = objects.*bootstrapExpressionBindings[index];
    }
    const auto evaluateMethod = heap.newCompiledMethod(
        {}, bindings, {}, std::to_underlying(Primitive::bootstrapEvaluate));
    heap.installMethod(stringClass, evaluateSelector, evaluateMethod);
    return objects;
}

} // namespace st80
