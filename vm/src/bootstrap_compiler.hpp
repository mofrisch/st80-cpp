#pragma once

#include "bootstrap.hpp"

#include <string_view>

namespace st80 {

// Compiles a decimal SmallInteger literal, optionally followed by the unary message yourself.
[[nodiscard]] Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                                             std::string_view source);

} // namespace st80
