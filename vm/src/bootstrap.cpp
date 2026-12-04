#include "bootstrap.hpp"
#include "interpreter.hpp"
#include "primitives.hpp"

#include <array>
#include <utility>

namespace st80 {

BootstrapObjects bootstrap(Heap& heap) {
    const auto smallIntegerClass = heap.newInstance({}, 0);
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

    const auto undefinedObjectClass = heap.newInstance({}, 0);
    const auto nilObject = heap.newInstance(undefinedObjectClass, 0);
    const auto trueClass = heap.newInstance({}, 0);
    const auto falseClass = heap.newInstance({}, 0);
    const auto trueObject = heap.newBoolean(trueClass, true);
    const auto falseObject = heap.newBoolean(falseClass, false);
    const auto terminalInputClass = heap.newInstance({}, 0);
    const auto standardInput = heap.newInstance(terminalInputClass, 0);
    const auto nextByteSelector = heap.newInstance({}, 0);
    const auto nextByteMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::nextByte));
    heap.installMethod(terminalInputClass, nextByteSelector, nextByteMethod);

    const auto stringClass = heap.newInstance({}, 0);
    const auto byteAtSelector = heap.newInstance({}, 0);
    const auto byteAtMethod = heap.newCompiledMethod(
        {}, {}, {}, std::to_underlying(Primitive::stringByteAt));
    heap.installMethod(stringClass, byteAtSelector, byteAtMethod);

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
    };
}

} // namespace st80
