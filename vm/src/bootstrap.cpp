#include "bootstrap.hpp"
#include "interpreter.hpp"
#include "primitives.hpp"

#include <array>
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

    // Compile yourself (^self) directly while bootstrapping the VM.
    constexpr std::array yourselfBytecodes{
        static_cast<std::byte>(Opcode::pushReceiver),
        static_cast<std::byte>(Opcode::returnTop),
    };
    const auto yourselfMethod = heap.newCompiledMethod({}, {}, yourselfBytecodes);
    heap.installMethod(smallIntegerClass, yourselfSelector, yourselfMethod);

    const auto additionMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::smallIntegerAdd));
    heap.installMethod(smallIntegerClass, additionSelector, additionMethod);

    const auto equalitySelector = heap.newInstance({}, 0);
    const auto equalityMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::smallIntegerEqual));
    heap.installMethod(smallIntegerClass, equalitySelector, equalityMethod);

    const auto lessThanSelector = heap.newInstance({}, 0);
    const auto lessThanMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::smallIntegerLessThan));
    heap.installMethod(smallIntegerClass, lessThanSelector, lessThanMethod);

    const auto floorDivideSelector = heap.newInstance({}, 0);
    const auto floorDivideMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::smallIntegerFloorDivide));
    heap.installMethod(smallIntegerClass, floorDivideSelector, floorDivideMethod);

    const auto moduloSelector = heap.newInstance({}, 0);
    const auto moduloMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::smallIntegerModulo));
    heap.installMethod(smallIntegerClass, moduloSelector, moduloMethod);

    const auto identitySelector = heap.newInstance({}, 0);
    const auto identityMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::objectIdentity));
    // The bootstrap has no inherited lookup yet, so install identity on each relevant class.
    heap.installMethod(smallIntegerClass, identitySelector, identityMethod);
    heap.installMethod(heap.classOf(nilObject), identitySelector, identityMethod);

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
    // Keep the expression compiler's bindings with this method so they survive another bootstrap.
    const auto evaluateMethod = heap.newCompiledMethod(
        {}, std::array{smallIntegerClass, yourselfSelector, additionSelector, nilObject, trueObject, falseObject,
                       invalidExpression},
        {}, std::to_underlying(Primitive::bootstrapEvaluate));
    heap.installMethod(stringClass, evaluateSelector, evaluateMethod);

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

    return {
        .smallIntegerClass = smallIntegerClass,
        .yourselfSelector = yourselfSelector,
        .additionSelector = additionSelector,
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
        .readLineFromSelector = heap.newInstance({}, 0),
        .evaluateSelector = evaluateSelector,
        .invalidExpression = invalidExpression,
        .printStringSelector = heap.newInstance({}, 0),
        .writeStringSelector = heap.newInstance({}, 0),
        .printResultOfSelector = heap.newInstance({}, 0),
    };
}

} // namespace st80
