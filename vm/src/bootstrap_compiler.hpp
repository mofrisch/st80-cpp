#pragma once

#include "bootstrap.hpp"

#include <string_view>

namespace st80 {

// Compiles a decimal SmallInteger literal, a send of yourself, or a sum of two literals.
[[nodiscard]] Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                                             std::string_view source);

} // namespace st80
