#pragma once

#include "heap.hpp"

namespace st80 {

struct BootstrapObjects {
    Oop smallIntegerClass;
    Oop yourselfSelector;
    Oop additionSelector;
    Oop nilObject;
    Oop trueObject;
    Oop falseObject;
    Oop standardInput;
    Oop nextByteSelector;
    Oop stringClass;
    Oop byteAtSelector;
    Oop identitySelector;
    Oop equalitySelector;
    Oop byteWriteBufferClass;
    Oop nextPutByteSelector;
    Oop contentsSelector;
    Oop standardOutput;
    Oop sizeSelector;
    Oop newSelector;
    Oop printDigitOnSelector;
    Oop readLineFromSelector;
    Oop evaluateSelector;
    Oop printStringSelector;
    Oop writeStringSelector;
};

// Installs the initial objects and methods. The returned handles belong to this heap.
[[nodiscard]] BootstrapObjects bootstrap(Heap& heap);

} // namespace st80
