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

    return {smallIntegerClass, yourselfSelector, additionSelector};
}

} // namespace st80
