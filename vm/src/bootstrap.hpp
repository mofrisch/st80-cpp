#pragma once

#include "heap.hpp"

namespace st80 {

struct BootstrapObjects {
    Oop smallIntegerClass;
    Oop yourselfSelector;
};

// Installs the initial class and method. The returned handles belong to this heap.
[[nodiscard]] BootstrapObjects bootstrap(Heap& heap);

} // namespace st80
