#pragma once

#include "bootstrap.hpp"

#include <stdexcept>
#include <string_view>

namespace st80 {

class BootstrapSourceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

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

// Installs a unary or one-argument method with an optional primitive and bytecode body.
[[nodiscard]] BootstrapMethod loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                                  std::string_view source);

// Installs the method on an existing class and returns its selector.
[[nodiscard]] Oop loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects, Oop klass,
                                      std::string_view source);

// Compiles integer literals, yourself, addition, subtraction, and ifTrue: on a Boolean literal.
// An ifTrue: block contains a single decimal SmallInteger literal.
// Throws BootstrapSourceError if the source cannot be compiled.
[[nodiscard]] Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                                             std::string_view source);

} // namespace st80
