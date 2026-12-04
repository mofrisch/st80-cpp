#include "bootstrap.hpp"
#include "interpreter.hpp"

#include <array>

namespace st80 {

BootstrapObjects bootstrap(Heap& heap) {
    const auto smallIntegerClass = heap.newInstance({}, 0);
    const auto yourselfSelector = heap.newInstance({}, 0);

    // Compile yourself (^self) directly while bootstrapping the VM.
    constexpr std::array yourselfBytecodes{
        static_cast<std::byte>(Opcode::pushReceiver),
        static_cast<std::byte>(Opcode::returnTop),
    };
    const auto yourselfMethod = heap.newCompiledMethod({}, {}, yourselfBytecodes);
    heap.installMethod(smallIntegerClass, yourselfSelector, yourselfMethod);

    return {smallIntegerClass, yourselfSelector};
}

} // namespace st80
