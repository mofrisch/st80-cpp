#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "primitives.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace st80 {
namespace {

constexpr std::string_view whitespace = " \t\r\n\f\v";

// The compact Blue Book forms encode their operand in the low bits of the opcode.
constexpr std::byte encode(Opcode opcode, unsigned operand = 0) {
    return static_cast<std::byte>(static_cast<unsigned>(opcode) + operand);
}

constexpr auto returnTop = encode(Opcode::returnTop);

void emitTemporary(std::vector<std::byte>& bytecodes, unsigned index,
                   Opcode compact, unsigned compactSlots, Opcode extended) {
    if (index < compactSlots) {
        bytecodes.push_back(encode(compact, index));
        return;
    }
    // In the extended descriptor, 01 selects the temporary frame.
    bytecodes.insert(bytecodes.end(), {encode(extended), static_cast<std::byte>(0x40 | index)});
}

void emitPushLiteral(std::vector<std::byte>& bytecodes, unsigned index) {
    if (index < 32) {
        bytecodes.push_back(encode(Opcode::pushLiteral, index));
    } else {
        bytecodes.insert(bytecodes.end(), {encode(Opcode::extendedPush), static_cast<std::byte>(0x80 | index)});
    }
}

void emitSend(std::vector<std::byte>& bytecodes, unsigned selectorIndex, unsigned argumentCount, bool super = false) {
    if (!super && selectorIndex < 16) {
        bytecodes.push_back(encode(Opcode::sendUnary, (argumentCount << 4) | selectorIndex));
    } else if (selectorIndex < 32) {
        bytecodes.insert(bytecodes.end(), {encode(super ? Opcode::extendedSuperSend : Opcode::extendedSend),
                                           static_cast<std::byte>((argumentCount << 5) | selectorIndex)});
    } else {
        bytecodes.insert(bytecodes.end(), {encode(super ? Opcode::doubleExtendedSuperSend : Opcode::doubleExtendedSend),
                                           static_cast<std::byte>(argumentCount),
                                           static_cast<std::byte>(selectorIndex)});
    }
}

void closeWhileTrueLoop(std::vector<std::byte>& bytecodes, std::size_t conditionStart,
                        std::optional<std::size_t> exitJump) {
    constexpr std::size_t jumpSize = 2;
    constexpr std::size_t longJumpBias = 4 * 256;
    const auto loopEnd = bytecodes.size() + jumpSize;
    const auto backDistance = loopEnd - conditionStart;
    if (backDistance > longJumpBias) {
        throw std::runtime_error("whileTrue: loop exceeds the Blue Book jump range");
    }

    // Both displacements start after their operands. The forward jump skips the back edge too.
    if (exitJump) {
        const auto exitDistance = loopEnd - (*exitJump + jumpSize);
        bytecodes[*exitJump] = encode(Opcode::longJumpIfFalse, static_cast<unsigned>(exitDistance >> 8));
        bytecodes[*exitJump + 1] = static_cast<std::byte>(exitDistance & 0xFF);
    }

    const auto encodedBack = longJumpBias - backDistance;
    bytecodes.insert(bytecodes.end(), {encode(Opcode::longJump, static_cast<unsigned>(encodedBack >> 8)),
                                       static_cast<std::byte>(encodedBack & 0xFF)});
}

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

std::string_view trimLeading(std::string_view text) {
    const auto first = text.find_first_not_of(whitespace);
    return first == std::string_view::npos ? std::string_view{} : text.substr(first);
}

bool consumePrefix(std::string_view& source, std::string_view prefix) {
    source = trimLeading(source);
    if (!source.starts_with(prefix)) {
        return false;
    }
    source.remove_prefix(prefix.size());
    return true;
}

std::string_view readIdentifier(std::string_view& source) {
    constexpr std::string_view characters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    constexpr std::string_view digits = "0123456789";
    source = trimLeading(source);
    if (source.empty() || digits.contains(source.front())) {
        return {};
    }
    const auto identifier = source.substr(0, source.find_first_not_of(characters));
    source.remove_prefix(identifier.size());
    return identifier;
}

Oop readMethodClass(const Heap& heap, std::string_view& source) {
    auto signature = source;
    const auto name = readIdentifier(signature);
    if (name.empty()) {
        return {};
    }
    auto className = std::string{name};
    if (!consumePrefix(signature, ">>")) {
        if (readIdentifier(signature) != "class" || !consumePrefix(signature, ">>")) {
            return {};
        }
        className += " class";
    }
    const auto klass = heap.findClass(className);
    if (!klass) {
        throw BootstrapSourceError("Unknown class in method header: " + className);
    }
    source = signature;
    return *klass;
}

std::string_view readClassSymbol(std::string_view& source) {
    if (!consumePrefix(source, "#")) {
        return {};
    }
    if (!consumePrefix(source, "'")) {
        return readIdentifier(source);
    }
    const auto close = source.find('\'');
    if (close == std::string_view::npos) {
        throw BootstrapSourceError("Unterminated class name symbol");
    }
    const auto name = source.substr(0, close);
    source.remove_prefix(close + 1);
    return name;
}

std::string readQuotedText(std::string_view& source) {
    std::string literal;
    while (true) {
        const auto quote = source.find('\'');
        if (quote == std::string_view::npos) {
            throw BootstrapSourceError("Unterminated String literal");
        }
        literal.append(source.substr(0, quote));
        source.remove_prefix(quote + 1);
        if (!source.starts_with('\'')) {
            return literal;
        }
        // A doubled quote denotes a single quote inside a Smalltalk literal.
        literal += '\'';
        source.remove_prefix(1);
    }
}

std::string_view readMethodArgument(std::string_view& source) {
    constexpr std::array<std::string_view, 5> reserved{"self", "super", "true", "false", "nil"};
    const auto argument = readIdentifier(source);
    return std::ranges::find(reserved, argument) == reserved.end() ? argument : std::string_view{};
}

std::int64_t parseSmallInteger(std::string_view literal) {
    if (literal.empty()) {
        throw BootstrapSourceError("Expected a decimal SmallInteger literal");
    }

    const auto* literalEnd = literal.data() + literal.size();
    std::int64_t value{};
    const auto [end, error] = std::from_chars(literal.data(), literalEnd, value);
    if (error == std::errc::result_out_of_range) {
        throw BootstrapSourceError("SmallInteger literal out of range");
    }
    if (error != std::errc{} || end != literalEnd) {
        throw BootstrapSourceError("Expected a decimal SmallInteger literal");
    }
    return value;
}

Oop installOnClass(Heap& heap, Oop klass, Oop method, Oop selector) {
    heap.installMethod(klass, selector, method);
    return selector;
}

BootstrapMethod installBootstrapMethod(Heap& heap, Oop method, Oop selector, Oop klass) {
    if (klass == Oop{}) {
        klass = heap.newInstance({}, 0);
    }
    const auto receiver = heap.newInstance(klass, 0);
    return {receiver, installOnClass(heap, klass, method, selector)};
}

} // namespace

void loadBootstrapClasses(Heap& heap, std::string_view source, std::span<const std::string_view> requiredClasses) {
    struct ClassDeclaration {
        std::string_view name;
        std::string_view superclass;
        std::string metaclass;
    };
    std::vector<ClassDeclaration> declarations;
    std::set<std::string_view> names;
    constexpr auto invalidDeclaration = "Expected superclass subclass: #Name. in bootstrap hierarchy";

    // Validate the source before creating objects. A subclass send needs its superclass to exist first.
    while (!trim(source).empty()) {
        const auto superclass = readIdentifier(source);
        if (superclass.empty() || !consumePrefix(source, "subclass:")) {
            throw BootstrapSourceError(invalidDeclaration);
        }
        const auto name = readClassSymbol(source);
        auto spelling = name;
        if (name.empty() || readIdentifier(spelling) != name || !consumePrefix(source, ".")) {
            throw BootstrapSourceError(invalidDeclaration);
        }
        if (heap.findClass(name) || names.contains(name)) {
            throw BootstrapSourceError("Duplicate class declaration: " + std::string{name});
        }
        auto metaclass = std::string{name} + " class";
        if (heap.findClass(metaclass)) {
            throw BootstrapSourceError("Duplicate metaclass: " + metaclass);
        }
        if (superclass != "nil" && !heap.findClass(superclass) && !names.contains(superclass)) {
            throw BootstrapSourceError("Unknown superclass: " + std::string{superclass});
        }
        names.insert(name);
        declarations.push_back({name, superclass, std::move(metaclass)});
    }
    if (!heap.findClass("Class") && !names.contains("Class")) {
        throw BootstrapSourceError("Bootstrap hierarchy requires Class");
    }
    if (!heap.findClass("Metaclass") && !names.contains("Metaclass")) {
        throw BootstrapSourceError("Bootstrap hierarchy requires Metaclass");
    }
    for (const auto name : requiredClasses) {
        if (!heap.findClass(name) && !names.contains(name)) {
            throw BootstrapSourceError("Missing bootstrap class: " + std::string{name});
        }
    }

    for (const auto& declaration : declarations) {
        const auto superclass = declaration.superclass == "nil" ? Oop{} : heap.findClass(declaration.superclass).value();
        static_cast<void>(heap.newClass(declaration.name, {}, superclass));
    }

    // Both roots are available now. Metaclasses follow the ordinary superclass chain.
    const auto classClass = heap.findClass("Class").value();
    const auto metaclassClass = heap.findClass("Metaclass").value();
    for (const auto& declaration : declarations) {
        const auto klass = heap.findClass(declaration.name).value();
        const auto superclass = heap.superclassOf(klass);
        const auto metaclassSuperclass = superclass == Oop{} ? classClass : heap.classOf(superclass);
        const auto metaclass = heap.newClass(declaration.metaclass, metaclassClass, metaclassSuperclass);
        heap.setClass(klass, metaclass);
    }
}

BootstrapScanner loadBootstrapScanner(Heap& heap, const BootstrapObjects& objects,
                                     std::string_view source) {
    constexpr auto invalidMethod = "Expected firstByteOf: with an argument and a byteAt: return";
    const auto klass = readMethodClass(heap, source);
    if (!consumePrefix(source, "firstByteOf:")) {
        throw std::runtime_error(invalidMethod);
    }

    const auto argument = readMethodArgument(source);
    if (argument.empty() || !consumePrefix(source, "^") ||
        readIdentifier(source) != argument || !consumePrefix(source, "byteAt:")) {
        throw std::runtime_error(invalidMethod);
    }

    const auto index = parseSmallInteger(trim(source));
    const auto indexLiteral = heap.newSmallInteger(objects.smallIntegerClass, index);
    constexpr std::array bytecodes{
        encode(Opcode::pushTemporary, 0), encode(Opcode::pushLiteral, 0),
        encode(Opcode::sendOne, 1), returnTop,
    };
    const auto method = heap.newCompiledMethod({}, std::array{indexLiteral, objects.byteAtSelector},
                                               bytecodes);

    const auto scanner = installBootstrapMethod(heap, method, heap.internSymbol("firstByteOf:"), klass);
    return {scanner.receiver, scanner.selector};
}

namespace {

struct CompiledBootstrapMethod {
    Oop method;
    Oop selector;
};

using SelectorBinding = std::pair<std::string_view, Oop>;

Oop literalConstant(const BootstrapObjects& objects, std::string_view name) {
    const std::array constants{
        SelectorBinding{"true", objects.trueObject},
        SelectorBinding{"false", objects.falseObject},
        SelectorBinding{"nil", objects.nilObject},
    };
    const auto constant = std::ranges::find(constants, name, &SelectorBinding::first);
    return constant == constants.end() ? Oop{} : constant->second;
}

Oop unarySelector(const BootstrapObjects& objects, std::string_view name) {
    const std::array selectors{
        SelectorBinding{"yourself", objects.yourselfSelector},
        SelectorBinding{"class", objects.classSelector},
        SelectorBinding{"name", objects.classNameSelector},
        SelectorBinding{"superclass", objects.superclassSelector},
        SelectorBinding{"not", objects.notSelector},
        SelectorBinding{"isNil", objects.isNilSelector},
        SelectorBinding{"notNil", objects.notNilSelector},
        SelectorBinding{"size", objects.sizeSelector},
        SelectorBinding{"asciiValue", objects.asciiValueSelector},
        SelectorBinding{"asString", objects.asStringSelector},
    };
    const auto binding = std::ranges::find(selectors, name, &SelectorBinding::first);
    return binding == selectors.end() ? Oop{} : binding->second;
}

Oop keywordSelector(const BootstrapObjects& objects, std::string_view name) {
    const std::array selectors{
        SelectorBinding{"isMemberOf", objects.isMemberOfSelector},
        SelectorBinding{"isKindOf", objects.isKindOfSelector},
        SelectorBinding{"inheritsFrom", objects.inheritsFromSelector},
        SelectorBinding{"quo", objects.quotientSelector},
        SelectorBinding{"at", objects.stringAtSelector},
        SelectorBinding{"byteAt", objects.byteAtSelector},
        SelectorBinding{"instVarAt", objects.instVarAtSelector},
    };
    const auto binding = std::ranges::find(selectors, name, &SelectorBinding::first);
    return binding == selectors.end() ? Oop{} : binding->second;
}

auto binarySelectors(const BootstrapObjects& objects) {
    // Test the two-character selectors before their shorter prefixes.
    return std::array{
        SelectorBinding{"==", objects.identitySelector},
        SelectorBinding{"~=", objects.notEqualSelector},
        SelectorBinding{"<=", objects.lessThanOrEqualSelector},
        SelectorBinding{">=", objects.greaterThanOrEqualSelector},
        SelectorBinding{"//", objects.floorDivideSelector},
        SelectorBinding{"\\\\", objects.moduloSelector},
        SelectorBinding{"=", objects.equalitySelector},
        SelectorBinding{"<", objects.lessThanSelector},
        SelectorBinding{">", objects.greaterThanSelector},
        SelectorBinding{"+", objects.additionSelector},
        SelectorBinding{"-", objects.subtractionSelector},
        SelectorBinding{"*", objects.multiplicationSelector},
        SelectorBinding{"&", objects.conjunctionSelector},
        SelectorBinding{"|", objects.disjunctionSelector},
    };
}

unsigned readPrimitiveNumber(std::string_view& source) {
    if (!consumePrefix(source, "<primitive:")) {
        return 0;
    }

    constexpr auto invalidPrimitive = "Expected a positive primitive number followed by >";
    const auto close = source.find('>');
    if (close == std::string_view::npos) {
        throw BootstrapSourceError(invalidPrimitive);
    }
    const auto number = trim(source.substr(0, close));
    if (number.empty()) {
        throw BootstrapSourceError(invalidPrimitive);
    }
    unsigned primitive{};
    const auto* numberEnd = number.data() + number.size();
    const auto [end, error] = std::from_chars(number.data(), numberEnd, primitive);
    if (error != std::errc{} || end != numberEnd || primitive == 0) {
        throw BootstrapSourceError(invalidPrimitive);
    }
    source.remove_prefix(close + 1);
    return primitive;
}

CompiledBootstrapMethod compileBootstrapMethod(Heap& heap, const BootstrapObjects& objects, Oop owner,
                                              std::string_view source) {
    constexpr auto invalidMethod = "Expected a unary or one-argument bootstrap method with a return";
    source = trim(source);
    const auto methodSource = source;
    auto spelling = readIdentifier(source);
    bool expectsArgument = true;
    if (spelling.empty()) {
        const auto selectors = binarySelectors(objects);
        const auto binding = std::ranges::find_if(selectors, [&](const auto& entry) {
            return source.starts_with(entry.first);
        });
        if (binding == selectors.end()) {
            throw std::runtime_error(invalidMethod);
        }
        source.remove_prefix(binding->first.size());
        spelling = binding->first;
    } else if (source.starts_with(':')) {
        source.remove_prefix(1);
        spelling = methodSource.substr(0, spelling.size() + 1);
    } else {
        if (trim(source).starts_with(':')) {
            throw std::runtime_error(invalidMethod);
        }
        expectsArgument = false;
    }

    std::string_view argument;
    if (expectsArgument) {
        argument = readMethodArgument(source);
        if (argument.empty()) {
            throw std::runtime_error(invalidMethod);
        }
    }
    const auto argumentCount = expectsArgument ? 1u : 0u;

    std::vector<std::string_view> localNames;
    if (consumePrefix(source, "|")) {
        // The Blue Book method header can describe up to 31 slots, including the argument.
        const auto maximumLocals = 31 - argumentCount;
        while (!consumePrefix(source, "|")) {
            const auto name = readMethodArgument(source);
            if (name.empty() || name == argument || std::ranges::find(localNames, name) != localNames.end()) {
                throw std::runtime_error("Invalid temporary declaration in bootstrap method");
            }
            if (localNames.size() == maximumLocals) {
                throw std::runtime_error("Too many temporaries in bootstrap method");
            }
            localNames.push_back(name);
        }
    }

    const auto primitive = readPrimitiveNumber(source);
    if (primitive != 0 && trim(source).empty()) {
        std::vector<Oop> bindings;
        // These implementation-private primitives need the bootstrap environment as literal data.
        if (primitive == std::to_underlying(Primitive::bootstrapEvaluate)) {
            for (const auto binding : bootstrapExpressionBindings) {
                bindings.push_back(objects.*binding);
            }
        } else if (primitive == std::to_underlying(Primitive::byteWriteBufferNew)) {
            bindings.push_back(objects.stringClass);
        }
        return {heap.newCompiledMethod({}, bindings, {}, primitive, localNames.size() + argumentCount),
                heap.internSymbol(spelling)};
    }

    std::vector<std::byte> bytecodes;
    std::vector literals{objects.nextByteSelector};
    // Reserve slots during compilation and allocate literal objects after validating the source.
    std::vector<std::pair<unsigned, std::int64_t>> integerLiterals;
    std::vector<std::pair<unsigned, std::string>> stringLiterals;
    const auto appendLiteral = [&](Oop object) {
        const auto index = literals.size();
        if (index >= 64) {
            throw std::runtime_error("Too many literals in bootstrap method");
        }
        literals.push_back(object);
        return static_cast<unsigned>(index);
    };
    const auto objectLiteral = [&](Oop object) {
        const auto found = std::ranges::find(literals, object);
        return found == literals.end() ? appendLiteral(object) : static_cast<unsigned>(found - literals.begin());
    };
    const auto localSlot = [&](std::string_view name) {
        const auto found = std::ranges::find(localNames, name);
        if (found == localNames.end()) {
            throw std::runtime_error(invalidMethod);
        }
        return static_cast<unsigned>(found - localNames.begin()) + argumentCount;
    };
    const auto emitLocal = [&](std::string_view name) {
        emitTemporary(bytecodes, localSlot(name), Opcode::pushTemporary, 16, Opcode::extendedPush);
    };
    const auto emitVariable = [&](std::string_view name) {
        if (name == "self") {
            bytecodes.push_back(encode(Opcode::pushReceiver));
        } else if (const auto constant = literalConstant(objects, name); constant != Oop{}) {
            emitPushLiteral(bytecodes, objectLiteral(constant));
        } else if (argumentCount == 1 && name == argument) {
            bytecodes.push_back(encode(Opcode::pushTemporary));
        } else {
            emitLocal(name);
        }
    };
    const auto emitIntegerLiteral = [&](std::string_view literal) {
        const auto value = parseSmallInteger(literal);
        const auto index = appendLiteral({});
        integerLiterals.emplace_back(index, value);
        emitPushLiteral(bytecodes, index);
    };
    const auto emitNextInteger = [&](std::string_view& text) {
        text = trim(text);
        const auto literal = text.substr(0, text.find_first_of(" \t\r\n\f\v.])"));
        text.remove_prefix(literal.size());
        emitIntegerLiteral(literal);
    };
    const auto emitStringLiteral = [&](std::string_view& text) {
        auto literal = readQuotedText(text);
        const auto index = appendLiteral({});
        stringLiterals.emplace_back(index, std::move(literal));
        emitPushLiteral(bytecodes, index);
    };
    const auto binary = binarySelectors(objects);
    const auto emitBinary = [&](std::string_view& text, bool super = false) {
        for (const auto& [spelling, selector] : binary) {
            if (consumePrefix(text, spelling)) {
                const auto index = objectLiteral(selector);
                const auto argumentName = readIdentifier(text);
                if (argumentName.empty()) {
                    emitNextInteger(text);
                } else {
                    emitVariable(argumentName);
                }
                emitSend(bytecodes, index, 1, super);
                return true;
            }
        }
        return false;
    };
    const auto emitNextPutByte = [&](std::string_view& text) {
        emitVariable(readIdentifier(text));
        emitSend(bytecodes, objectLiteral(objects.nextPutByteSelector), 1);
    };
    const std::array unaryLocalSelectors{
        SelectorBinding{"contents", objects.contentsSelector},
        SelectorBinding{"evaluate", objects.evaluateSelector},
        SelectorBinding{"printString", objects.printStringSelector},
    };
    const std::array streamSelectors{
        SelectorBinding{"printDigitOn", objects.printDigitOnSelector},
        SelectorBinding{"printOn", objects.printOnSelector},
        SelectorBinding{"printNegativeOn", objects.printNegativeOnSelector},
        SelectorBinding{"writeString", objects.writeStringSelector},
        SelectorBinding{"printResultOf", objects.printResultOfSelector},
        SelectorBinding{"nextPutByte", objects.nextPutByteSelector},
        SelectorBinding{"nextPutQuotedByte", objects.nextPutQuotedByteSelector},
    };
    const auto emitStreamSend = [&](std::string_view selector, std::string_view& text) {
        const auto binding = std::ranges::find(streamSelectors, selector, &SelectorBinding::first);
        if (binding == streamSelectors.end() || !consumePrefix(text, ":")) {
            return false;
        }
        emitVariable(readIdentifier(text));
        emitSend(bytecodes, objectLiteral(binding->second), 1);
        return true;
    };
    const auto emitKeyword = [&](std::string_view name, std::string_view& text) {
        const auto selector = keywordSelector(objects, name);
        if (selector == Oop{} || !consumePrefix(text, ":")) {
            return false;
        }
        const auto operand = readIdentifier(text);
        if (operand.empty()) {
            emitNextInteger(text);
        } else {
            emitVariable(operand);
        }
        emitSend(bytecodes, objectLiteral(selector), 1);
        return true;
    };
    bool usesSuper = false;
    const auto emitExpression = [&](std::string_view& text, std::string_view name) {
        if (name.empty()) {
            if (text.empty()) {
                throw std::runtime_error(invalidMethod);
            }
            if (consumePrefix(text, "'")) {
                emitStringLiteral(text);
            } else {
                emitNextInteger(text);
            }
        } else if (const auto constant = literalConstant(objects, name); constant != Oop{}) {
            emitPushLiteral(bytecodes, objectLiteral(constant));
        } else if (name == "super") {
            if (!heap.isClass(owner) || heap.superclassOf(owner) == Oop{}) {
                throw BootstrapSourceError("A super send requires a method class with a superclass");
            }
            bytecodes.push_back(encode(Opcode::pushReceiver));
            usesSuper = true;
            if (!emitBinary(text, true)) {
                const auto selector = unarySelector(objects, readIdentifier(text));
                if (selector == Oop{}) {
                    throw BootstrapSourceError("Expected a supported message after super");
                }
                emitSend(bytecodes, objectLiteral(selector), 0, true);
            }
        } else if (name == "self") {
            bytecodes.push_back(encode(Opcode::pushReceiver));
            if (emitBinary(text)) {
                return;
            }
            const auto selector = readIdentifier(text);
            const auto unary = unarySelector(objects, selector);
            if (selector.empty()) {
                return;
            } else if (unary != Oop{}) {
                emitSend(bytecodes, objectLiteral(unary), 0);
            } else if (selector == "contents") {
                emitSend(bytecodes, objectLiteral(objects.contentsSelector), 0);
            } else if (selector == "nextPutByte" && consumePrefix(text, ":")) {
                emitNextPutByte(text);
            } else if (!emitStreamSend(selector, text) && !emitKeyword(selector, text)) {
                throw std::runtime_error(invalidMethod);
            }
        } else if (name == argument) {
            bytecodes.push_back(encode(Opcode::pushTemporary));
            if (emitBinary(text)) {
                return;
            }
            const auto selector = readIdentifier(text);
            if (selector == "nextByte") {
                bytecodes.push_back(encode(Opcode::sendUnary));
            } else if (selector == "size") {
                emitSend(bytecodes, objectLiteral(objects.sizeSelector), 0);
            } else if (selector == "evaluate") {
                emitSend(bytecodes, objectLiteral(objects.evaluateSelector), 0);
            } else if (selector == "byteAt" && consumePrefix(text, ":")) {
                emitLocal(readIdentifier(text));
                emitSend(bytecodes, objectLiteral(objects.byteAtSelector), 1);
            } else if (selector == "nextPutByte" && consumePrefix(text, ":")) {
                emitNextPutByte(text);
            } else if (!selector.empty() && !emitStreamSend(selector, text)) {
                throw std::runtime_error(invalidMethod);
            }
        } else if (name == "ByteWriteBuffer" && std::ranges::find(localNames, name) == localNames.end()) {
            if (readIdentifier(text) != "new") {
                throw std::runtime_error(invalidMethod);
            }
            emitPushLiteral(bytecodes, objectLiteral(objects.byteWriteBufferClass));
            emitSend(bytecodes, objectLiteral(objects.newSelector), 0);
        } else {
            emitLocal(name);
            if (!emitBinary(text)) {
                auto tail = text;
                const auto selector = readIdentifier(tail);
                const auto unary = std::ranges::find(unaryLocalSelectors, selector, &SelectorBinding::first);
                const auto objectUnary = unarySelector(objects, selector);
                if (unary != unaryLocalSelectors.end()) {
                    text = tail;
                    emitSend(bytecodes, objectLiteral(unary->second), 0);
                } else if (objectUnary != Oop{}) {
                    text = tail;
                    emitSend(bytecodes, objectLiteral(objectUnary), 0);
                } else if (selector == "readLineFrom" && consumePrefix(tail, ":")) {
                    text = tail;
                    emitVariable(readIdentifier(text));
                    emitSend(bytecodes, objectLiteral(objects.readLineFromSelector), 1);
                } else if (emitStreamSend(selector, tail) || emitKeyword(selector, tail)) {
                    text = tail;
                }
            }
        }
    };

    const auto emitIntegerComparison = [&](std::string_view name, std::string_view operand, Oop selector) {
        const auto index = objectLiteral(selector);
        emitVariable(name);
        operand = trim(operand);
        if (std::ranges::find(localNames, operand) != localNames.end()) {
            emitLocal(operand);
        } else {
            emitIntegerLiteral(operand);
        }
        emitSend(bytecodes, index, 1);
    };

    const auto emitGuard = [&](std::string_view& text) {
        constexpr auto invalidGuard = "Expected a nil or integer comparison before ifTrue: [^expression]";
        const auto conditionEnd = text.find(')');
        if (conditionEnd == std::string_view::npos) {
            throw std::runtime_error(invalidGuard);
        }
        auto condition = text.substr(0, conditionEnd);
        text.remove_prefix(conditionEnd + 1);
        const auto tested = readIdentifier(condition);
        if (tested.empty() || !consumePrefix(text, "ifTrue:") ||
            !consumePrefix(text, "[") || !consumePrefix(text, "^")) {
            throw std::runtime_error(invalidGuard);
        }

        if (consumePrefix(condition, "==")) {
            const auto operand = trim(condition);
            if (operand != "nil" && (operand.empty() || operand != argument) &&
                std::ranges::find(localNames, operand) == localNames.end()) {
                throw std::runtime_error(invalidGuard);
            }
            emitLocal(tested);
            emitVariable(operand);
            emitSend(bytecodes, objectLiteral(objects.identitySelector), 1);
        } else if (consumePrefix(condition, "=")) {
            emitIntegerComparison(tested, condition, objects.equalitySelector);
        } else if (consumePrefix(condition, "<")) {
            emitIntegerComparison(tested, condition, objects.lessThanSelector);
        } else {
            throw std::runtime_error(invalidGuard);
        }
        const auto exitJump = bytecodes.size();
        bytecodes.emplace_back();

        const auto returned = readIdentifier(text);
        emitExpression(text, returned);
        bytecodes.push_back(returnTop);
        consumePrefix(text, ".");
        if (!consumePrefix(text, "]")) {
            throw std::runtime_error(invalidGuard);
        }

        // The inlined return exits this method. A false condition skips the return expression.
        const auto blockSize = bytecodes.size() - exitJump - 1;
        bytecodes[exitJump] = encode(Opcode::jumpIfFalse, static_cast<unsigned>(blockSize - 1));
    };

    const auto emitStatement = [&](std::string_view& text, bool returns) {
        if (!returns && consumePrefix(text, "(")) {
            emitGuard(text);
            return;
        }
        const auto name = readIdentifier(text);
        if (!returns && consumePrefix(text, ":=")) {
            const auto slot = localSlot(name);
            const auto value = readIdentifier(text);
            emitExpression(text, value);
            emitTemporary(bytecodes, slot, Opcode::storeAndPopTemporary, 8, Opcode::extendedStoreAndPop);
        } else {
            emitExpression(text, name);
            bytecodes.push_back(returns ? returnTop : encode(Opcode::popTop));
        }
    };

    const auto emitWhileTrue = [&] {
        constexpr auto invalidLoop = "Expected [temporary = operand] or [true] before whileTrue: [statements]";
        constexpr auto invalidBody = "Expected a period or closing bracket in whileTrue: body";
        const auto conditionEnd = source.find(']');
        if (conditionEnd == std::string_view::npos) {
            throw std::runtime_error(invalidLoop);
        }
        auto condition = trim(source.substr(0, conditionEnd));
        source.remove_prefix(conditionEnd + 1);
        if (!consumePrefix(source, "whileTrue:") || !consumePrefix(source, "[")) {
            throw std::runtime_error(invalidLoop);
        }

        const auto conditionStart = bytecodes.size();
        const auto alwaysRepeats = condition == "true";
        std::optional<std::size_t> exitJump;
        if (!alwaysRepeats) {
            const auto name = readIdentifier(condition);
            if (name.empty() || !consumePrefix(condition, "=")) {
                throw std::runtime_error(invalidLoop);
            }
            emitIntegerComparison(name, condition, objects.equalitySelector);
            exitJump = bytecodes.size();
            bytecodes.resize(*exitJump + 2);
        }

        while (!consumePrefix(source, "]")) {
            if (source.empty()) {
                throw std::runtime_error(invalidBody);
            }
            emitStatement(source, false);
            if (!consumePrefix(source, ".") && !source.starts_with(']')) {
                throw std::runtime_error(invalidBody);
            }
        }
        closeWhileTrueLoop(bytecodes, conditionStart, exitJump);
        return alwaysRepeats;
    };

    while (true) {
        const auto returns = consumePrefix(source, "^");
        auto endsMethod = returns;
        if (!returns && consumePrefix(source, "[")) {
            endsMethod = emitWhileTrue();
        } else {
            emitStatement(source, returns);
        }

        const auto hasPeriod = consumePrefix(source, ".");
        // A literal-true loop has no fallthrough even when its returns are inside the body.
        if (endsMethod && trim(source).empty()) {
            break;
        }
        if (returns || !hasPeriod) {
            throw std::runtime_error(invalidMethod);
        }
    }

    for (const auto& [index, value] : integerLiterals) {
        literals[index] = heap.newSmallInteger(objects.smallIntegerClass, value);
    }
    for (const auto& [index, value] : stringLiterals) {
        literals[index] = heap.newString(objects.stringClass, value);
    }
    if (usesSuper) {
        const auto association = heap.newInstance(heap.findClass("Association").value(), 2);
        const auto fields = heap.fields(association);
        fields[0] = heap.internSymbol(heap.className(owner));
        fields[1] = owner;
        static_cast<void>(appendLiteral(association));
    }
    return {heap.newCompiledMethod({}, literals, bytecodes, primitive, localNames.size() + argumentCount),
            heap.internSymbol(spelling)};
}

} // namespace

BootstrapMethod loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                    std::string_view source) {
    const auto klass = readMethodClass(heap, source);
    const auto [method, selector] = compileBootstrapMethod(heap, objects, klass, source);
    return installBootstrapMethod(heap, method, selector, klass);
}

Oop loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects, Oop klass,
                        std::string_view source) {
    const auto declared = readMethodClass(heap, source);
    if (declared != Oop{} && declared != klass) {
        throw BootstrapSourceError("Method header names a different class");
    }
    const auto [method, selector] = compileBootstrapMethod(heap, objects, klass, source);
    return installOnClass(heap, klass, method, selector);
}

Oop loadQualifiedBootstrapMethod(Heap& heap, const BootstrapObjects& objects, std::string_view source) {
    const auto klass = readMethodClass(heap, source);
    if (klass == Oop{}) {
        throw BootstrapSourceError("Expected ClassName>> in method header");
    }
    const auto [method, selector] = compileBootstrapMethod(heap, objects, klass, source);
    return installOnClass(heap, klass, method, selector);
}

namespace {

class ExpressionCompiler {
public:
    ExpressionCompiler(Heap& heap, const BootstrapObjects& objects, std::string_view source)
        : heap_(heap), objects_(objects), source_(source) {}

    Oop compile() {
        emitExpression(0);
        if (!trim(source_).empty()) {
            throw BootstrapSourceError("Unexpected text after expression");
        }
        bytecodes_.push_back(returnTop);

        // Allocate heap objects only after the whole expression has been accepted.
        std::vector<Oop> objects;
        objects.reserve(literals_.size());
        for (const auto& literal : literals_) {
            if (const auto* integer = std::get_if<std::int64_t>(&literal)) {
                objects.push_back(heap_.newSmallInteger(objects_.smallIntegerClass, *integer));
            } else if (const auto* string = std::get_if<std::string>(&literal)) {
                objects.push_back(heap_.newString(objects_.stringClass, *string));
            } else if (const auto* symbol = std::get_if<SymbolLiteral>(&literal)) {
                objects.push_back(heap_.internSymbol(symbol->spelling));
            } else {
                objects.push_back(std::get<Oop>(literal));
            }
        }
        return heap_.newCompiledMethod({}, objects, bytecodes_);
    }

private:
    struct SymbolLiteral {
        std::string spelling;
        bool operator==(const SymbolLiteral&) const = default;
    };
    using Literal = std::variant<Oop, std::int64_t, std::string, SymbolLiteral>;

    unsigned appendLiteral(Literal literal) {
        const auto index = literals_.size();
        if (index >= 64) {
            throw BootstrapSourceError("Too many literals in bootstrap expression");
        }
        literals_.push_back(literal);
        return static_cast<unsigned>(index);
    }

    unsigned objectLiteral(Literal literal) {
        const auto found = std::ranges::find(literals_, literal);
        return found == literals_.end() ? appendLiteral(std::move(literal))
                                        : static_cast<unsigned>(found - literals_.begin());
    }

    void emitPrimary(unsigned depth) {
        if (consumePrefix(source_, "(")) {
            emitExpression(depth + 1);
            if (!consumePrefix(source_, ")")) {
                throw BootstrapSourceError("Expected a closing parenthesis");
            }
            return;
        }

        if (consumePrefix(source_, "'")) {
            emitPushLiteral(bytecodes_, appendLiteral(readQuotedText(source_)));
            return;
        }
        if (consumePrefix(source_, "#")) {
            if (consumePrefix(source_, "'")) {
                emitPushLiteral(bytecodes_, objectLiteral(SymbolLiteral{readQuotedText(source_)}));
            } else {
                const auto symbol = readIdentifier(source_);
                if (symbol.empty()) {
                    throw BootstrapSourceError("Expected a Symbol after #");
                }
                emitPushLiteral(bytecodes_, objectLiteral(SymbolLiteral{std::string{symbol}}));
            }
            return;
        }
        if (consumePrefix(source_, "$")) {
            if (source_.empty()) {
                throw BootstrapSourceError("Expected a character after $");
            }
            const auto character = heap_.characterObject(static_cast<unsigned char>(source_.front()));
            if (!character) {
                throw BootstrapSourceError("Character literals require a bootstrapped character table");
            }
            source_.remove_prefix(1);
            emitPushLiteral(bytecodes_, objectLiteral(*character));
            return;
        }

        const auto name = readIdentifier(source_);
        if (!name.empty()) {
            if (const auto constant = literalConstant(objects_, name); constant != Oop{}) {
                emitPushLiteral(bytecodes_, objectLiteral(constant));
                return;
            }
            if (const auto klass = heap_.findClass(name)) {
                emitPushLiteral(bytecodes_, objectLiteral(*klass));
                return;
            }
            throw BootstrapSourceError("Expected a decimal SmallInteger literal");
        }

        constexpr std::string_view digits = "0123456789";
        const auto end = source_.find_first_not_of(digits, source_.starts_with('-') ? 1 : 0);
        const auto spelling = source_.substr(0, end);
        const auto integer = parseSmallInteger(spelling);
        source_.remove_prefix(spelling.size());
        emitPushLiteral(bytecodes_, appendLiteral(integer));
    }

    void emitUnary(unsigned depth) {
        emitPrimary(depth);
        while (true) {
            auto tail = source_;
            const auto name = readIdentifier(tail);
            if (name.empty() || tail.starts_with(':')) {
                return;
            }
            const auto selector = unarySelector(objects_, name);
            if (selector == Oop{}) {
                throw BootstrapSourceError("Unsupported unary message");
            }
            source_ = tail;
            emitSend(bytecodes_, objectLiteral(selector), 0);
        }
    }

    void emitIfTrue(unsigned depth) {
        constexpr auto missingBlock = "Expected a bracketed block after ifTrue:";
        if (!consumePrefix(source_, "[")) {
            throw BootstrapSourceError(missingBlock);
        }
        constexpr std::size_t jumpSize = 2;
        const auto falseJump = bytecodes_.size();
        bytecodes_.resize(falseJump + jumpSize);
        emitExpression(depth + 1);
        if (!consumePrefix(source_, "]")) {
            throw BootstrapSourceError(missingBlock);
        }

        const auto endJump = bytecodes_.size();
        bytecodes_.resize(endJump + jumpSize);
        const auto falseStart = bytecodes_.size();
        emitPushLiteral(bytecodes_, objectLiteral(objects_.nilObject));

        const auto falseOffset = falseStart - (falseJump + jumpSize);
        if (falseOffset >= 1024) {
            throw BootstrapSourceError("ifTrue: block exceeds the Blue Book jump range");
        }
        bytecodes_[falseJump] = encode(Opcode::longJumpIfFalse, static_cast<unsigned>(falseOffset >> 8));
        bytecodes_[falseJump + 1] = static_cast<std::byte>(falseOffset & 0xFF);
        // The true path skips the one literal push on the false path.
        bytecodes_[endJump] = encode(Opcode::longJump, 4);
        bytecodes_[endJump + 1] = static_cast<std::byte>(bytecodes_.size() - falseStart);
    }

    void emitBinary(unsigned depth) {
        emitUnary(depth);
        const auto selectors = binarySelectors(objects_);
        while (true) {
            source_ = trimLeading(source_);
            const auto binding = std::ranges::find_if(selectors, [&](const auto& entry) {
                return source_.starts_with(entry.first);
            });
            if (binding == selectors.end()) {
                break;
            }
            source_.remove_prefix(binding->first.size());
            emitUnary(depth);
            emitSend(bytecodes_, objectLiteral(binding->second), 1);
        }
    }

    void emitExpression(unsigned depth) {
        if (depth >= 128) {
            throw BootstrapSourceError("Bootstrap expression is nested too deeply");
        }
        emitBinary(depth);
        if (consumePrefix(source_, "ifTrue:")) {
            emitIfTrue(depth);
            return;
        }
        auto tail = source_;
        const auto name = readIdentifier(tail);
        if (!tail.starts_with(':')) {
            return;
        }
        if (const auto selector = keywordSelector(objects_, name); selector != Oop{}) {
            source_ = tail.substr(1);
            emitBinary(depth);
            emitSend(bytecodes_, objectLiteral(selector), 1);
        }
    }

    Heap& heap_;
    const BootstrapObjects& objects_;
    std::string_view source_;
    std::vector<Literal> literals_;
    std::vector<std::byte> bytecodes_;
};

} // namespace

Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                               std::string_view source) {
    return ExpressionCompiler{heap, objects, source}.compile();
}

} // namespace st80
