#pragma once

#include "bootstrap.hpp"

#include <array>
#include <stdexcept>
#include <string_view>

namespace st80 {

class BootstrapSourceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// String>>evaluate stores these bindings in its method's literal frame.
inline constexpr std::array bootstrapExpressionBindings{
    &BootstrapObjects::smallIntegerClass,
    &BootstrapObjects::yourselfSelector,
    &BootstrapObjects::nilObject,
    &BootstrapObjects::trueObject,
    &BootstrapObjects::falseObject,
    &BootstrapObjects::invalidExpression,
    &BootstrapObjects::additionSelector,
    &BootstrapObjects::subtractionSelector,
    &BootstrapObjects::multiplicationSelector,
    &BootstrapObjects::moduloSelector,
    &BootstrapObjects::floorDivideSelector,
    &BootstrapObjects::identitySelector,
    &BootstrapObjects::equalitySelector,
    &BootstrapObjects::notEqualSelector,
    &BootstrapObjects::lessThanSelector,
    &BootstrapObjects::greaterThanSelector,
    &BootstrapObjects::lessThanOrEqualSelector,
    &BootstrapObjects::greaterThanOrEqualSelector,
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

// Compiles literals, parenthesized expressions, yourself, binary sends and inlined ifTrue:.
// Throws BootstrapSourceError if the source cannot be compiled.
[[nodiscard]] Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                                             std::string_view source);

} // namespace st80
