#pragma once

#include "bootstrap.hpp"

#include <iosfwd>

namespace st80 {

// Reads length-prefixed evaluation and Class Browser requests on the same heap.
void runWorkspace(Heap& heap, const BootstrapObjects& objects, std::istream& input, std::ostream& output);

} // namespace st80
