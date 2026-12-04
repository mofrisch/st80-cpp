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

// The bootstrap compiler primitives store these bindings in their method literals.
inline constexpr std::array bootstrapCompilerBindings{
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
    &BootstrapObjects::nextByteSelector,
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

// Creates a subclass and its metaclass after validating the complete declaration.
[[nodiscard]] Oop defineBootstrapSubclass(Heap& heap, Oop superclass, std::string_view name,
                                          std::string_view instanceVariables);

// Installs a firstByteOf: method whose body returns its argument's byte at a literal index.
[[nodiscard]] BootstrapScanner loadBootstrapScanner(Heap& heap, const BootstrapObjects& objects,
                                                    std::string_view source);

// Installs a source method with an optional primitive declaration.
[[nodiscard]] BootstrapMethod loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                                  std::string_view source);

// Installs the method on an existing class and returns its selector. An expected selector
// restricts installation to replacing that existing method on the same class.
[[nodiscard]] Oop loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects, Oop klass,
                                      std::string_view source, std::string_view expectedSelector = {});

// Installs a ClassName>>method or ClassName class>>method on the class named in the source.
[[nodiscard]] Oop loadQualifiedBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                               std::string_view source);

// Registers the selector before compiling the kernel, where methods may refer to later definitions.
void declareQualifiedBootstrapMethod(Heap& heap, std::string_view source);

// Compiles a REPL do-it and returns the value of its last statement when executed.
// Throws BootstrapSourceError if the source cannot be compiled.
[[nodiscard]] Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                                             std::string_view source);

} // namespace st80
