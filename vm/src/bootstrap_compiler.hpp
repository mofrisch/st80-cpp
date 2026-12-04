#pragma once

#include "bootstrap.hpp"

#include <array>
#include <span>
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
    &BootstrapObjects::classSelector,
    &BootstrapObjects::classNameSelector,
    &BootstrapObjects::superclassSelector,
    &BootstrapObjects::notSelector,
    &BootstrapObjects::isNilSelector,
    &BootstrapObjects::notNilSelector,
    &BootstrapObjects::asciiValueSelector,
    &BootstrapObjects::asStringSelector,
    &BootstrapObjects::instVarAtSelector,
    &BootstrapObjects::isMemberOfSelector,
    &BootstrapObjects::isKindOfSelector,
    &BootstrapObjects::inheritsFromSelector,
    &BootstrapObjects::nilObject,
    &BootstrapObjects::trueObject,
    &BootstrapObjects::falseObject,
    &BootstrapObjects::invalidExpression,
    &BootstrapObjects::stringClass,
    &BootstrapObjects::stringAtSelector,
    &BootstrapObjects::byteAtSelector,
    &BootstrapObjects::sizeSelector,
    &BootstrapObjects::additionSelector,
    &BootstrapObjects::subtractionSelector,
    &BootstrapObjects::multiplicationSelector,
    &BootstrapObjects::moduloSelector,
    &BootstrapObjects::floorDivideSelector,
    &BootstrapObjects::quotientSelector,
    &BootstrapObjects::conjunctionSelector,
    &BootstrapObjects::disjunctionSelector,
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

// Registers classes from superclass subclass: #Name declarations and creates their metaclasses.
// Required classes must be present in the source or already registered.
void loadBootstrapClasses(Heap& heap, std::string_view source,
                          std::span<const std::string_view> requiredClasses = {});

// Installs a firstByteOf: method whose body returns its argument's byte at a literal index.
[[nodiscard]] BootstrapScanner loadBootstrapScanner(Heap& heap, const BootstrapObjects& objects,
                                                    std::string_view source);

// Installs a unary or one-argument method with an optional primitive and bytecode body.
[[nodiscard]] BootstrapMethod loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                                  std::string_view source);

// Installs the method on an existing class and returns its selector.
[[nodiscard]] Oop loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects, Oop klass,
                                      std::string_view source);

// Installs a ClassName>>method or ClassName class>>method on the class named in the source.
[[nodiscard]] Oop loadQualifiedBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                               std::string_view source);

// Registers the selector before compiling the kernel, where methods may refer to later definitions.
void declareQualifiedBootstrapMethod(Heap& heap, std::string_view source);

// Compiles literals, parenthesized expressions, yourself, binary sends and inlined ifTrue:.
// Throws BootstrapSourceError if the source cannot be compiled.
[[nodiscard]] Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                                             std::string_view source);

} // namespace st80
