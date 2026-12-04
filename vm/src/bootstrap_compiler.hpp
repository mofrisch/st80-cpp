#pragma once

#include "bootstrap.hpp"

#include <string_view>

namespace st80 {

struct BootstrapScanner {
    Oop receiver;
    Oop firstByteOfSelector;
};

struct BootstrapMethod {
    Oop receiver;
    Oop selector;
};

// Installs a firstByteOf: method whose body returns its argument's byte at a literal index.
[[nodiscard]] BootstrapScanner loadBootstrapScanner(Heap& heap, const BootstrapObjects& objects,
                                                    std::string_view source);

// Installs a one-argument method that sends nextByte to its argument and ends with an explicit return.
[[nodiscard]] BootstrapMethod loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                                  std::string_view source);

// Compiles integer literals, yourself, addition, and ifTrue: on a Boolean literal.
// An ifTrue: block contains a single decimal SmallInteger literal.
[[nodiscard]] Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                                             std::string_view source);

} // namespace st80
