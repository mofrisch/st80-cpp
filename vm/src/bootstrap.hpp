#pragma once

#include "heap.hpp"

namespace st80 {

struct BootstrapObjects {
    Oop smallIntegerClass;
    Oop yourselfSelector;
    Oop additionSelector;
    Oop subtractionSelector;
    Oop multiplicationSelector;
    Oop nilObject;
    Oop trueObject;
    Oop falseObject;
    Oop standardInput;
    Oop nextByteSelector;
    Oop stringClass;
    Oop byteAtSelector;
    Oop identitySelector;
    Oop equalitySelector;
    Oop lessThanSelector;
    Oop greaterThanSelector;
    Oop lessThanOrEqualSelector;
    Oop greaterThanOrEqualSelector;
    Oop notEqualSelector;
    Oop floorDivideSelector;
    Oop moduloSelector;
    Oop byteWriteBufferClass;
    Oop nextPutByteSelector;
    Oop contentsSelector;
    Oop standardOutput;
    Oop sizeSelector;
    Oop newSelector;
    Oop printDigitOnSelector;
    Oop printOnSelector;
    Oop printNegativeOnSelector;
    Oop readLineFromSelector;
    Oop evaluateSelector;
    Oop invalidExpression;
    Oop printStringSelector;
    Oop writeStringSelector;
    Oop printResultOfSelector;
};

// Installs the initial objects and methods. The returned handles belong to this heap.
[[nodiscard]] BootstrapObjects bootstrap(Heap& heap);

} // namespace st80
