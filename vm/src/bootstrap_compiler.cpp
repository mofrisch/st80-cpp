#include "bootstrap_compiler.hpp"
#include "bootstrap_literals.hpp"
#include "interpreter.hpp"
#include "primitives.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace st80 {
namespace {

using bootstrap_source::LiteralSymbol;
using bootstrap_source::LiteralValue;
using bootstrap_source::consumePrefix;
using bootstrap_source::materializeLiteral;
using bootstrap_source::readArrayLiteral;
using bootstrap_source::readBinarySpelling;
using bootstrap_source::readCharacterLiteral;
using bootstrap_source::readIdentifier;
using bootstrap_source::readIntegerLiteral;
using bootstrap_source::readKeywordPart;
using bootstrap_source::readQuotedText;
using bootstrap_source::readSymbolText;
using bootstrap_source::trim;
using bootstrap_source::trimLeading;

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

void emitPushLiteral(std::vector<std::byte>& bytecodes, unsigned index, bool variable = false) {
    if (index < 32) {
        bytecodes.push_back(encode(variable ? Opcode::pushLiteralVariable : Opcode::pushLiteral, index));
    } else {
        const auto descriptor = (variable ? 0xC0 : 0x80) | index;
        bytecodes.insert(bytecodes.end(), {encode(Opcode::extendedPush), static_cast<std::byte>(descriptor)});
    }
}

void emitSend(std::vector<std::byte>& bytecodes, unsigned selectorIndex, unsigned argumentCount, bool super = false) {
    if (!super && selectorIndex < 16 && argumentCount <= 2) {
        bytecodes.push_back(encode(Opcode::sendUnary, (argumentCount << 4) | selectorIndex));
    } else if (selectorIndex < 32 && argumentCount <= 7) {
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
        throw BootstrapSourceError("whileTrue: loop exceeds the Blue Book jump range");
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

std::string_view readMethodArgument(std::string_view& source) {
    constexpr std::array<std::string_view, 6> reserved{"self", "super", "thisContext", "true", "false", "nil"};
    const auto argument = readIdentifier(source);
    return std::ranges::find(reserved, argument) == reserved.end() ? argument : std::string_view{};
}

std::vector<std::string_view> readInstanceVariableNames(std::string_view source) {
    std::vector<std::string_view> variables;
    while (!trim(source).empty()) {
        const auto variable = readMethodArgument(source);
        if (variable.empty()) {
            throw BootstrapSourceError("Invalid instance variable declaration");
        }
        variables.push_back(variable);
    }
    return variables;
}

std::string checkedMetaclassName(const Heap& heap, std::string_view name) {
    if (heap.findClass(name)) {
        throw BootstrapSourceError("Duplicate class declaration: " + std::string{name});
    }
    auto metaclassName = std::string{name} + " class";
    if (heap.findClass(metaclassName)) {
        throw BootstrapSourceError("Duplicate metaclass: " + metaclassName);
    }
    return metaclassName;
}

void createMetaclass(Heap& heap, Oop klass, std::string_view name, Oop classClass, Oop metaclassClass) {
    const auto superclass = heap.superclassOf(klass);
    const auto metaclassSuperclass = superclass == Oop{} ? classClass : heap.classOf(superclass);
    const auto metaclass = heap.newClass(name, metaclassClass, metaclassSuperclass);
    heap.setClass(klass, metaclass);
}

Oop installOnClass(Heap& heap, Oop klass, Oop method, Oop selector, std::string_view source) {
    heap.installMethod(klass, selector, method, source);
    return selector;
}

BootstrapMethod installBootstrapMethod(Heap& heap, Oop method, Oop selector, Oop klass, std::string_view source) {
    if (klass == Oop{}) {
        klass = heap.newInstance({}, 0);
    }
    const auto receiver = heap.newInstance(klass, 0);
    return {receiver, installOnClass(heap, klass, method, selector, source)};
}

} // namespace

void loadBootstrapClasses(Heap& heap, std::string_view source, std::span<const std::string_view> requiredClasses) {
    struct ClassDeclaration {
        std::string_view name;
        std::string_view superclass;
        std::string metaclass;
    };
    std::vector<ClassDeclaration> declarations;
    std::map<std::string_view, Heap::ClassLayout> layouts;
    constexpr auto invalidDeclaration = "Expected superclass subclass: #Name. in bootstrap hierarchy";

    // Validate the source before creating objects. A subclass send needs its superclass to exist first.
    while (!trim(source).empty()) {
        const auto superclass = readIdentifier(source);
        const auto declaration = readIdentifier(source);
        std::optional<IndexingKind> indexing;
        if (declaration == "variableSubclass") {
            indexing = IndexingKind::pointers;
        } else if (declaration == "variableByteSubclass") {
            indexing = IndexingKind::bytes;
        } else if (declaration == "variableWordSubclass") {
            indexing = IndexingKind::words;
        } else if (declaration != "subclass") {
            throw BootstrapSourceError(invalidDeclaration);
        }
        if (superclass.empty() || !consumePrefix(source, ":")) {
            throw BootstrapSourceError(invalidDeclaration);
        }
        const auto name = readClassSymbol(source);
        auto spelling = name;
        std::string variableText;
        std::vector<std::string_view> variables;
        if (consumePrefix(source, "instanceVariableNames:")) {
            if (!consumePrefix(source, "'")) {
                throw BootstrapSourceError("Expected a String of instance variable names");
            }
            variableText = readQuotedText(source);
            variables = readInstanceVariableNames(variableText);
        }
        if (name.empty() || readIdentifier(spelling) != name || !consumePrefix(source, ".")) {
            throw BootstrapSourceError(invalidDeclaration);
        }
        if (layouts.contains(name)) {
            throw BootstrapSourceError("Duplicate class declaration: " + std::string{name});
        }
        auto metaclass = checkedMetaclassName(heap, name);
        Heap::ClassLayout inherited;
        if (superclass != "nil") {
            if (const auto pending = layouts.find(superclass); pending != layouts.end()) {
                inherited = pending->second;
            } else if (const auto existing = heap.findClass(superclass)) {
                inherited = heap.classLayout(*existing);
            } else {
                throw BootstrapSourceError("Unknown superclass: " + std::string{superclass});
            }
        }
        try {
            layouts.emplace(name, Heap::extendClassLayout(std::move(inherited), variables, indexing));
        } catch (const std::invalid_argument& error) {
            throw BootstrapSourceError(error.what());
        }
        declarations.push_back({name, superclass, std::move(metaclass)});
    }
    if (!heap.findClass("Class") && !layouts.contains("Class")) {
        throw BootstrapSourceError("Bootstrap hierarchy requires Class");
    }
    if (!heap.findClass("Metaclass") && !layouts.contains("Metaclass")) {
        throw BootstrapSourceError("Bootstrap hierarchy requires Metaclass");
    }
    for (const auto name : requiredClasses) {
        if (!heap.findClass(name) && !layouts.contains(name)) {
            throw BootstrapSourceError("Missing bootstrap class: " + std::string{name});
        }
    }

    for (const auto& declaration : declarations) {
        const auto superclass = declaration.superclass == "nil" ? Oop{} : heap.findClass(declaration.superclass).value();
        const auto klass = heap.newClass(declaration.name, {}, superclass);
        heap.installClassLayout(klass, std::move(layouts.at(declaration.name)));
    }

    // Both roots are available now. Metaclasses follow the ordinary superclass chain.
    const auto classClass = heap.findClass("Class").value();
    const auto metaclassClass = heap.findClass("Metaclass").value();
    for (const auto& declaration : declarations) {
        const auto klass = heap.findClass(declaration.name).value();
        createMetaclass(heap, klass, declaration.metaclass, classClass, metaclassClass);
    }
}

Oop defineBootstrapSubclass(Heap& heap, Oop superclass, std::string_view name,
                           std::string_view instanceVariables) {
    auto spelling = name;
    if (name.empty() || name.front() < 'A' || name.front() > 'Z' || readIdentifier(spelling) != name) {
        throw BootstrapSourceError("Expected an uppercase class name");
    }

    const auto classClass = heap.findClass("Class");
    const auto metaclassClass = heap.findClass("Metaclass");
    if (!classClass || !metaclassClass || !heap.isClass(superclass)) {
        throw BootstrapSourceError("Expected an ordinary superclass");
    }
    const auto superclassMetaclass = heap.findClass(std::string{heap.className(superclass)} + " class");
    if (!superclassMetaclass || heap.classOf(superclass) != *superclassMetaclass ||
        heap.classOf(*superclassMetaclass) != *metaclassClass) {
        throw BootstrapSourceError("Expected an ordinary superclass");
    }

    const auto metaclassName = checkedMetaclassName(heap, name);
    const auto variables = readInstanceVariableNames(instanceVariables);
    Heap::ClassLayout layout;
    try {
        layout = Heap::extendClassLayout(heap.classLayout(superclass), variables, std::nullopt);
    } catch (const std::invalid_argument& error) {
        throw BootstrapSourceError(error.what());
    }

    const auto klass = heap.newClass(name, {}, superclass);
    heap.installClassLayout(klass, std::move(layout));
    createMetaclass(heap, klass, metaclassName, *classClass, *metaclassClass);
    return klass;
}

BootstrapScanner loadBootstrapScanner(Heap& heap, const BootstrapObjects& objects,
                                     std::string_view source) {
    constexpr auto invalidMethod = "Expected firstByteOf: with an argument and a byteAt: return";
    const auto original = source;
    const auto klass = readMethodClass(heap, source);
    if (!consumePrefix(source, "firstByteOf:")) {
        throw BootstrapSourceError(invalidMethod);
    }

    const auto argument = readMethodArgument(source);
    if (argument.empty() || !consumePrefix(source, "^") ||
        readIdentifier(source) != argument || !consumePrefix(source, "byteAt:")) {
        throw BootstrapSourceError(invalidMethod);
    }

    const auto index = readIntegerLiteral(source);
    if (!trimLeading(source).empty()) {
        throw BootstrapSourceError("Expected a complete SmallInteger literal");
    }
    const auto indexLiteral = heap.newSmallInteger(objects.smallIntegerClass, index);
    constexpr std::array bytecodes{
        encode(Opcode::pushTemporary, 0), encode(Opcode::pushLiteral, 0),
        encode(Opcode::sendOne, 1), returnTop,
    };
    const auto method = heap.newCompiledMethod({}, std::array{indexLiteral, objects.byteAtSelector},
                                               bytecodes);

    const auto scanner = installBootstrapMethod(heap, method, heap.internSymbol("firstByteOf:"), klass, original);
    return {scanner.receiver, scanner.selector};
}

namespace {

struct CompiledBootstrapMethod {
    Oop method;
    Oop selector;
};

constexpr auto invalidMethod = "Invalid bootstrap method";

bool consumeAssignment(std::string_view& source) {
    return consumePrefix(source, ":=") || consumePrefix(source, "←");
}

std::optional<std::string_view> afterDelimited(std::string_view source, char opening, char closing) {
    source = trimLeading(source);
    if (!source.starts_with(opening)) {
        return std::nullopt;
    }
    source.remove_prefix(1);
    unsigned depth = 1;
    while (!(source = trimLeading(source)).empty()) {
        const auto token = source.front();
        source.remove_prefix(1);
        if (token == '\'') {
            static_cast<void>(readQuotedText(source));
        } else if (token == '$') {
            if (!source.empty()) {
                source.remove_prefix(1);
            }
        } else if (token == opening) {
            ++depth;
        } else if (token == closing && --depth == 0) {
            return source;
        }
    }
    return std::nullopt;
}

bool endsStatement(std::string_view source) {
    source = trimLeading(source);
    return source.empty() || source.starts_with('.') || source.starts_with(']');
}

struct MethodPattern {
    std::string selector;
    std::vector<std::string_view> arguments;
};

MethodPattern readMethodPattern(std::string_view& source) {
    MethodPattern pattern;
    const auto readArgument = [&] {
        const auto name = readMethodArgument(source);
        if (name.empty() || std::ranges::find(pattern.arguments, name) != pattern.arguments.end()) {
            throw BootstrapSourceError(invalidMethod);
        }
        pattern.arguments.push_back(name);
    };
    if (auto part = readKeywordPart(source); !part.empty()) {
        do {
            pattern.selector.append(part);
            readArgument();
            part = readKeywordPart(source);
        } while (!part.empty());
    } else if (const auto name = readIdentifier(source); !name.empty()) {
        if (trimLeading(source).starts_with(':')) {
            throw BootstrapSourceError(invalidMethod);
        }
        pattern.selector = name;
    } else {
        pattern.selector = readBinarySpelling(source);
        if (pattern.selector.empty()) {
            throw BootstrapSourceError(invalidMethod);
        }
        readArgument();
    }
    if (pattern.arguments.size() > 31) {
        throw BootstrapSourceError("Too many arguments in bootstrap method");
    }
    return pattern;
}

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

std::string_view readBinaryMessage(std::string_view& source) {
    auto tail = source;
    const auto message = readBinarySpelling(tail);
    if (message.size() == 2 && message.back() == '-' &&
        !tail.empty() && tail.front() >= '0' && tail.front() <= '9') {
        // Keep adjacent negative operands accepted by the terminal bootstrap.
        source = trimLeading(source).substr(1);
        return message.substr(0, 1);
    }
    if (!message.empty()) {
        source = tail;
    }
    return message;
}

LiteralValue symbolLiteral(const Heap& heap, std::string_view spelling) {
    if (const auto symbol = heap.findSymbol(spelling)) {
        return {*symbol};
    }
    return {LiteralSymbol{std::string{spelling}}};
}

std::vector<Oop> materializeLiterals(Heap& heap, const BootstrapObjects& objects,
                                    std::span<const LiteralValue> literals) {
    std::vector<Oop> result;
    result.reserve(literals.size());
    for (const auto& literal : literals) {
        result.push_back(materializeLiteral(heap, objects, literal));
    }
    return result;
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
                                              std::string_view source, bool doIt = false,
                                              std::string_view expectedSelector = {}) {
    source = trimLeading(source);
    const auto [spelling, arguments] = doIt ? MethodPattern{} : readMethodPattern(source);
    if (!expectedSelector.empty() && spelling != expectedSelector) {
        throw BootstrapSourceError("Der Selektor der ausgewählten Methode muss gleich bleiben.");
    }
    const auto argumentCount = arguments.size();

    std::vector<std::string_view> localNames;
    if (consumePrefix(source, "|")) {
        // The Blue Book method header can describe up to 31 slots, including the argument.
        const auto maximumLocals = 31 - argumentCount;
        while (!consumePrefix(source, "|")) {
            const auto name = readMethodArgument(source);
            if (name.empty() || std::ranges::find(arguments, name) != arguments.end() ||
                std::ranges::find(localNames, name) != localNames.end()) {
                throw BootstrapSourceError("Invalid temporary declaration in bootstrap method");
            }
            if (localNames.size() == maximumLocals) {
                throw BootstrapSourceError("Too many temporaries in bootstrap method");
            }
            localNames.push_back(name);
        }
    }

    const auto primitive = doIt ? 0u : readPrimitiveNumber(source);
    if (primitive != 0 && trimLeading(source).empty()) {
        std::vector<Oop> bindings;
        // These implementation-private primitives need the bootstrap environment as literal data.
        if (primitive == std::to_underlying(Primitive::bootstrapEvaluate) ||
            primitive == std::to_underlying(Primitive::bootstrapCompileMethod)) {
            for (const auto binding : bootstrapCompilerBindings) {
                bindings.push_back(objects.*binding);
            }
        } else if (primitive == std::to_underlying(Primitive::byteWriteBufferNew)) {
            bindings.push_back(objects.stringClass);
        }
        return {heap.newCompiledMethod({}, bindings, {}, primitive, localNames.size() + argumentCount),
                heap.internSymbol(spelling)};
    }

    std::vector<std::byte> bytecodes;
    // Keep source literals and new selectors unallocated until the source has been validated.
    std::vector<LiteralValue> literals;
    if (!doIt) {
        literals.push_back({objects.nextByteSelector});
    }
    const auto appendLiteral = [&](LiteralValue literal) {
        const auto index = literals.size();
        if (index >= 64) {
            throw BootstrapSourceError("Too many literals in bootstrap method");
        }
        literals.push_back(std::move(literal));
        return static_cast<unsigned>(index);
    };
    const auto objectLiteral = [&](LiteralValue literal) {
        const auto found = std::ranges::find(literals, literal);
        return found == literals.end() ? appendLiteral(std::move(literal))
                                       : static_cast<unsigned>(found - literals.begin());
    };
    const auto fieldNames = heap.isClass(owner) ? heap.instanceVariableNames(owner) : std::span<const std::string>{};
    std::vector<std::pair<std::string_view, unsigned>> blockArguments;
    auto temporaryCount = argumentCount + localNames.size();
    const auto slotOf = [&](std::string_view name, auto names) -> std::optional<unsigned> {
        const auto found = std::ranges::find(names, name);
        if (found == names.end()) {
            return std::nullopt;
        }
        return static_cast<unsigned>(found - names.begin());
    };
    const auto temporarySlot = [&](std::string_view name) -> std::optional<unsigned> {
        const auto block = std::ranges::find_last(blockArguments, name,
                                                  &std::pair<std::string_view, unsigned>::first);
        if (!block.empty()) {
            return block.front().second;
        }
        if (const auto argument = slotOf(name, std::span{arguments})) {
            return argument;
        }
        if (const auto temporary = slotOf(name, std::span{localNames})) {
            return static_cast<unsigned>(argumentCount) + *temporary;
        }
        return std::nullopt;
    };
    const auto emitVariable = [&](std::string_view name) {
        if (name == "self") {
            bytecodes.push_back(encode(Opcode::pushReceiver));
        } else if (name == "thisContext") {
            bytecodes.push_back(encode(Opcode::pushActiveContext));
        } else if (const auto constant = literalConstant(objects, name); constant != Oop{}) {
            emitPushLiteral(bytecodes, objectLiteral({constant}));
        } else if (const auto temporary = temporarySlot(name)) {
            emitTemporary(bytecodes, *temporary, Opcode::pushTemporary, 16, Opcode::extendedPush);
        } else if (const auto field = slotOf(name, fieldNames)) {
            if (*field >= 64) {
                throw BootstrapSourceError("Instance variable exceeds the Blue Book bytecode range");
            }
            if (*field < 16) {
                bytecodes.push_back(encode(Opcode::pushField, *field));
            } else {
                bytecodes.insert(bytecodes.end(), {encode(Opcode::extendedPush), static_cast<std::byte>(*field)});
            }
        } else if (const auto association = heap.findGlobalAssociation(name)) {
            emitPushLiteral(bytecodes, objectLiteral({*association}), true);
        } else if (const auto klass = heap.findClass(name)) {
            emitPushLiteral(bytecodes, objectLiteral({*klass}));
        } else {
            throw BootstrapSourceError(invalidMethod);
        }
    };
    const auto emitSourceLiteral = [&](LiteralValue literal) {
        emitPushLiteral(bytecodes, appendLiteral(std::move(literal)));
    };

    bool usesSuper = false;
    unsigned expressionDepth = 0;
    std::function<void(std::string_view&, std::string_view)> emitExpression;
    std::function<void(std::string_view&)> emitBlock;
    const auto emitPrimary = [&](std::string_view& text, std::string_view name) {
        if (!name.empty()) {
            emitVariable(name == "super" ? "self" : name);
            return;
        }
        if (consumePrefix(text, "[")) {
            emitBlock(text);
        } else if (consumePrefix(text, "(")) {
            const auto inner = readIdentifier(text);
            emitExpression(text, inner);
            if (!consumePrefix(text, ")")) {
                throw BootstrapSourceError("Expected a closing parenthesis");
            }
        } else if (consumePrefix(text, "'")) {
            emitSourceLiteral({readQuotedText(text)});
        } else if (consumePrefix(text, "#(")) {
            emitSourceLiteral({readArrayLiteral(heap, text)});
        } else if (consumePrefix(text, "#")) {
            emitPushLiteral(bytecodes, objectLiteral(symbolLiteral(heap, readSymbolText(text))));
        } else if (consumePrefix(text, "$")) {
            emitPushLiteral(bytecodes, objectLiteral({readCharacterLiteral(heap, text)}));
        } else {
            if (text.empty()) {
                throw BootstrapSourceError(invalidMethod);
            }
            emitSourceLiteral({readIntegerLiteral(text)});
        }
    };
    struct MessageReceiver {
        std::size_t afterReceiver;
        bool toSuperclass;
    };
    using LastMessage = std::optional<MessageReceiver>;
    const auto send = [&](LiteralValue selector, unsigned count, bool& super) {
        emitSend(bytecodes, objectLiteral(std::move(selector)), count, super);
        if (std::exchange(super, false)) {
            usesSuper = true;
        }
    };
    const auto emitReceiver = [&](std::string_view& text, std::string_view name, bool super) {
        if (super && (!heap.isClass(owner) || heap.superclassOf(owner) == Oop{})) {
            throw BootstrapSourceError("A super send requires a method class with a superclass");
        }
        emitPrimary(text, name);
    };
    const auto emitUnaryMessage = [&](std::string_view& text, bool& super, LastMessage& lastMessage) {
        auto tail = text;
        const auto message = readIdentifier(tail);
        if (message.empty() || tail.starts_with(':')) {
            return false;
        }
        text = tail;
        lastMessage = MessageReceiver{bytecodes.size(), super};
        send(symbolLiteral(heap, message), 0, super);
        return true;
    };
    const auto emitUnaryMessages = [&](std::string_view& text, bool& super, LastMessage& lastMessage) {
        while (emitUnaryMessage(text, super, lastMessage)) {
        }
    };
    const auto emitBinaryMessage = [&](std::string_view& text, bool& super, LastMessage& lastMessage) {
        const auto message = readBinaryMessage(text);
        if (message.empty()) {
            return false;
        }
        auto selector = symbolLiteral(heap, message);
        lastMessage = MessageReceiver{bytecodes.size(), super};
        // Preserve the literal order of the bootstrap's original comparison bytecodes.
        if (message != "==") {
            static_cast<void>(objectLiteral(selector));
        }
        const auto operand = readIdentifier(text);
        bool operandSuper = operand == "super";
        emitReceiver(text, operand, operandSuper);
        LastMessage operandMessage;
        emitUnaryMessages(text, operandSuper, operandMessage);
        if (operandSuper) {
            throw BootstrapSourceError("Expected a message after super");
        }
        send(std::move(selector), 1, super);
        return true;
    };
    const auto emitBinaryMessages = [&](std::string_view& text, bool& super, LastMessage& lastMessage) {
        while (emitBinaryMessage(text, super, lastMessage)) {
        }
    };
    const auto emitKeywordMessage = [&](std::string_view& text, bool& super, LastMessage& lastMessage) {
        auto part = readKeywordPart(text);
        if (part.empty()) {
            return false;
        }
        lastMessage = MessageReceiver{bytecodes.size(), super};
        std::string message;
        unsigned count = 0;
        do {
            message.append(part);
            const auto operand = readIdentifier(text);
            bool operandSuper = operand == "super";
            emitReceiver(text, operand, operandSuper);
            LastMessage operandMessage;
            emitUnaryMessages(text, operandSuper, operandMessage);
            emitBinaryMessages(text, operandSuper, operandMessage);
            if (operandSuper) {
                throw BootstrapSourceError("Expected a message after super");
            }
            ++count;
            part = readKeywordPart(text);
        } while (!part.empty());
        if (count > 31) {
            throw BootstrapSourceError(invalidMethod);
        }
        send(symbolLiteral(heap, message), count, super);
        return true;
    };
    const auto emitMessages = [&](std::string_view& text, bool& super) {
        LastMessage lastMessage;
        emitUnaryMessages(text, super, lastMessage);
        emitBinaryMessages(text, super, lastMessage);
        emitKeywordMessage(text, super, lastMessage);
        if (super) {
            throw BootstrapSourceError("Expected a message after super");
        }
        return lastMessage;
    };
    const auto keepCascadeReceiver = [&](std::size_t afterReceiver) {
        // Keep a copy below the send so the next message can use the same receiver.
        bytecodes.insert(bytecodes.begin() + static_cast<std::ptrdiff_t>(afterReceiver),
                         encode(Opcode::duplicateTop));
        bytecodes.push_back(encode(Opcode::popTop));
    };
    emitExpression = [&](std::string_view& text, std::string_view name) {
        if (expressionDepth >= 128) {
            throw BootstrapSourceError("Bootstrap expression is nested too deeply");
        }
        ++expressionDepth;
        bool super = name == "super";
        emitReceiver(text, name, super);
        const auto first = emitMessages(text, super);
        if (consumePrefix(text, ";")) {
            if (!first) {
                throw BootstrapSourceError("Expected a message before the cascade");
            }
            if (first->toSuperclass) {
                throw BootstrapSourceError("A cascade cannot send directly to super");
            }
            keepCascadeReceiver(first->afterReceiver);
            while (true) {
                const auto armStart = bytecodes.size();
                bool sendToSuper = false;
                LastMessage arm;
                if (!emitUnaryMessage(text, sendToSuper, arm) &&
                    !emitBinaryMessage(text, sendToSuper, arm) &&
                    !emitKeywordMessage(text, sendToSuper, arm)) {
                    throw BootstrapSourceError("Expected a message after ;");
                }
                if (!consumePrefix(text, ";")) {
                    break;
                }
                keepCascadeReceiver(armStart);
            }
        }
        --expressionDepth;
    };

    const auto emitGuard = [&](std::string_view& text) {
        constexpr auto invalidGuard = "Expected (condition) ifTrue: [^expression]";
        const auto receiver = readIdentifier(text);
        emitExpression(text, receiver);
        if (!consumePrefix(text, ")") || !consumePrefix(text, "ifTrue:") ||
            !consumePrefix(text, "[") || !consumePrefix(text, "^")) {
            throw BootstrapSourceError(invalidGuard);
        }
        const auto exitJump = bytecodes.size();
        bytecodes.emplace_back();

        const auto returned = readIdentifier(text);
        emitExpression(text, returned);
        bytecodes.push_back(returnTop);
        consumePrefix(text, ".");
        if (!consumePrefix(text, "]")) {
            throw BootstrapSourceError(invalidGuard);
        }

        // The inlined return exits this method. A false condition skips the return expression.
        const auto blockSize = bytecodes.size() - exitJump - 1;
        if (blockSize <= 8) {
            bytecodes[exitJump] = encode(Opcode::jumpIfFalse, static_cast<unsigned>(blockSize - 1));
        } else {
            if (blockSize >= 1024) {
                throw BootstrapSourceError("ifTrue: block exceeds the Blue Book jump range");
            }
            bytecodes[exitJump] = encode(Opcode::longJumpIfFalse, static_cast<unsigned>(blockSize >> 8));
            bytecodes.insert(bytecodes.begin() + static_cast<std::ptrdiff_t>(exitJump + 1),
                             static_cast<std::byte>(blockSize & 0xFF));
        }
    };

    const auto lastStatement = [](std::string_view text, bool inBlock) {
        consumePrefix(text, ".");
        const auto rest = trimLeading(text);
        return inBlock ? rest.starts_with(']') : rest.empty();
    };
    const auto isInlineGuard = [](std::string_view text) {
        const auto afterCondition = afterDelimited(text, '(', ')');
        if (!afterCondition) {
            return false;
        }
        text = *afterCondition;
        if (!consumePrefix(text, "ifTrue:")) {
            return false;
        }
        const auto afterBlock = afterDelimited(text, '[', ']');
        return consumePrefix(text, "[") && consumePrefix(text, "^") &&
            (!afterBlock || endsStatement(*afterBlock));
    };
    const auto emitStatement = [&](std::string_view& text, bool returns, bool inBlock = false,
                                   bool inDoIt = false) {
        if (!returns && !inBlock && !inDoIt && isInlineGuard(text)) {
            consumePrefix(text, "(");
            emitGuard(text);
            return;
        }
        const auto name = readIdentifier(text);
        const auto disposition = [&] {
            if (returns) {
                return Opcode::returnTop;
            }
            if ((inBlock || inDoIt) && lastStatement(text, inBlock)) {
                return inBlock ? Opcode::returnBlockTop : Opcode::returnTop;
            }
            return Opcode::popTop;
        };
        if (!returns && consumeAssignment(text)) {
            const auto temporary = temporarySlot(name);
            const auto field = slotOf(name, fieldNames);
            if (!temporary && !field) {
                throw BootstrapSourceError(invalidMethod);
            }
            if (!temporary && *field >= 64) {
                throw BootstrapSourceError("Instance variable exceeds the Blue Book bytecode range");
            }
            const auto value = readIdentifier(text);
            emitExpression(text, value);
            if (const auto finish = disposition(); finish != Opcode::popTop) {
                const auto descriptor = temporary ? 0x40 | *temporary : *field;
                bytecodes.insert(bytecodes.end(), {encode(Opcode::extendedStore), static_cast<std::byte>(descriptor),
                                                   encode(finish)});
            } else if (temporary) {
                emitTemporary(bytecodes, *temporary, Opcode::storeAndPopTemporary, 8, Opcode::extendedStoreAndPop);
            } else if (*field < 8) {
                bytecodes.push_back(encode(Opcode::storeAndPopField, *field));
            } else {
                bytecodes.insert(bytecodes.end(), {encode(Opcode::extendedStoreAndPop), static_cast<std::byte>(*field)});
            }
        } else {
            emitExpression(text, name);
            bytecodes.push_back(encode(disposition()));
        }
    };

    emitBlock = [&](std::string_view& text) {
        const auto firstArgument = blockArguments.size();
        while (consumePrefix(text, ":")) {
            const auto name = readMethodArgument(text);
            const auto scope = std::span{blockArguments}.subspan(firstArgument);
            if (name.empty() || std::ranges::find(scope, name, &std::pair<std::string_view, unsigned>::first)
                                    != scope.end() || temporaryCount == 31) {
                throw BootstrapSourceError("Invalid block argument in bootstrap method");
            }
            blockArguments.emplace_back(name, static_cast<unsigned>(temporaryCount++));
        }
        const auto count = blockArguments.size() - firstArgument;
        if (count != 0 && !consumePrefix(text, "|")) {
            throw BootstrapSourceError("Expected | after block arguments");
        }

        bytecodes.push_back(encode(Opcode::pushActiveContext));
        if (count <= 2) {
            bytecodes.push_back(encode(Opcode::pushZero, static_cast<unsigned>(count)));
        } else {
            emitSourceLiteral({static_cast<std::int64_t>(count)});
        }
        emitSend(bytecodes, objectLiteral(symbolLiteral(heap, "blockCopy:")), 1);
        const auto jump = bytecodes.size();
        bytecodes.resize(jump + 2);

        // The block activation starts with its arguments on the operand stack.
        for (auto argument = blockArguments.size(); argument > firstArgument; --argument) {
            emitTemporary(bytecodes, blockArguments[argument - 1].second,
                          Opcode::storeAndPopTemporary, 8, Opcode::extendedStoreAndPop);
        }
        if (consumePrefix(text, "]")) {
            emitVariable("nil");
            bytecodes.push_back(encode(Opcode::returnBlockTop));
        } else {
            while (true) {
                const auto returns = consumePrefix(text, "^");
                emitStatement(text, returns, true);
                const auto period = consumePrefix(text, ".");
                if (consumePrefix(text, "]")) {
                    break;
                }
                if (returns || !period) {
                    throw BootstrapSourceError("Expected a period or closing bracket in block body");
                }
            }
        }
        blockArguments.resize(firstArgument);
        const auto displacement = bytecodes.size() - jump - 2;
        if (displacement >= 1024) {
            throw BootstrapSourceError("Block exceeds the Blue Book jump range");
        }
        bytecodes[jump] = encode(Opcode::longJump, static_cast<unsigned>(4 + (displacement >> 8)));
        bytecodes[jump + 1] = static_cast<std::byte>(displacement & 0xFF);
    };

    const auto emitWhileTrue = [&] {
        constexpr auto invalidLoop = "Expected [condition] whileTrue: [statements]";
        constexpr auto invalidBody = "Expected a period or closing bracket in whileTrue: body";
        const auto conditionStart = bytecodes.size();
        const auto receiver = readIdentifier(source);
        const auto alwaysRepeats = receiver == "true" && trimLeading(source).starts_with(']');
        std::optional<std::size_t> exitJump;
        if (!alwaysRepeats) {
            emitExpression(source, receiver);
            exitJump = bytecodes.size();
            bytecodes.resize(*exitJump + 2);
        }
        if (!consumePrefix(source, "]") || !consumePrefix(source, "whileTrue:") || !consumePrefix(source, "[")) {
            throw BootstrapSourceError(invalidLoop);
        }

        while (!consumePrefix(source, "]")) {
            if (source.empty()) {
                throw BootstrapSourceError(invalidBody);
            }
            emitStatement(source, false);
            if (!consumePrefix(source, ".") && !source.starts_with(']')) {
                throw BootstrapSourceError(invalidBody);
            }
        }
        closeWhileTrueLoop(bytecodes, conditionStart, exitJump);
        return alwaysRepeats;
    };

    const auto isInlineLoop = [](std::string_view text) {
        const auto afterCondition = afterDelimited(text, '[', ']');
        if (!afterCondition || !consumePrefix(text, "[") ||
            trimLeading(text).starts_with(':') || trimLeading(text).starts_with(']')) {
            return false;
        }
        text = *afterCondition;
        if (!consumePrefix(text, "whileTrue:")) {
            return false;
        }
        const auto afterBody = afterDelimited(text, '[', ']');
        return consumePrefix(text, "[") && (!afterBody || endsStatement(*afterBody));
    };

    while (!trimLeading(source).empty()) {
        const auto returns = consumePrefix(source, "^");
        auto endsMethod = returns;
        if (!doIt && !returns && isInlineLoop(source)) {
            consumePrefix(source, "[");
            endsMethod = emitWhileTrue();
        } else {
            emitStatement(source, returns, false, doIt);
        }

        const auto hasPeriod = consumePrefix(source, ".");
        // A literal-true loop has no fallthrough even when its returns are inside the body.
        if (trimLeading(source).empty()) {
            if (!endsMethod && !doIt) {
                bytecodes.push_back(encode(Opcode::returnReceiver));
            }
            break;
        }
        if (returns || !hasPeriod) {
            throw BootstrapSourceError(invalidMethod);
        }
    }
    if (bytecodes.empty()) {
        bytecodes.push_back(encode(doIt ? Opcode::returnNil : Opcode::returnReceiver));
    }

    if (usesSuper) {
        const auto association = heap.newInstance(heap.findClass("Association").value(), 2);
        const auto fields = heap.fields(association);
        fields[0] = heap.internSymbol(heap.className(owner));
        fields[1] = owner;
        static_cast<void>(appendLiteral({association}));
    }
    return {heap.newCompiledMethod({}, materializeLiterals(heap, objects, literals), bytecodes, primitive, temporaryCount),
            doIt ? Oop{} : heap.internSymbol(spelling)};
}

} // namespace

BootstrapMethod loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                    std::string_view source) {
    const auto original = source;
    const auto klass = readMethodClass(heap, source);
    const auto [method, selector] = compileBootstrapMethod(heap, objects, klass, source);
    return installBootstrapMethod(heap, method, selector, klass, original);
}

Oop loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects, Oop klass,
                        std::string_view source, std::string_view expectedSelector) {
    const auto original = source;
    const auto declared = readMethodClass(heap, source);
    if (declared != Oop{} && declared != klass) {
        throw BootstrapSourceError("Method header names a different class");
    }
    if (!expectedSelector.empty()) {
        const auto existingSelector = heap.findSymbol(expectedSelector);
        if (!existingSelector || !heap.lookupLocalMethod(klass, *existingSelector)) {
            throw BootstrapSourceError("Die ausgewählte Methode ist auf dieser Seite nicht definiert.");
        }
    }
    const auto [method, selector] = compileBootstrapMethod(heap, objects, klass, source, false, expectedSelector);
    return installOnClass(heap, klass, method, selector, original);
}

void declareQualifiedBootstrapMethod(Heap& heap, std::string_view source) {
    if (readMethodClass(heap, source) == Oop{}) {
        throw BootstrapSourceError("Expected ClassName>> in method header");
    }
    static_cast<void>(heap.internSymbol(readMethodPattern(source).selector));
}

Oop loadQualifiedBootstrapMethod(Heap& heap, const BootstrapObjects& objects, std::string_view source) {
    const auto original = source;
    const auto klass = readMethodClass(heap, source);
    if (klass == Oop{}) {
        throw BootstrapSourceError("Expected ClassName>> in method header");
    }
    const auto [method, selector] = compileBootstrapMethod(heap, objects, klass, source);
    return installOnClass(heap, klass, method, selector, original);
}

namespace {

struct GeneralExpression {};

class ExpressionCompiler {
public:
    ExpressionCompiler(Heap& heap, const BootstrapObjects& objects, std::string_view source)
        : heap_(heap), objects_(objects), source_(source) {}

    Oop compile() {
        auto prefix = trimLeading(source_);
        if (prefix.starts_with('|') || prefix.starts_with('^') ||
            (!readIdentifier(prefix).empty() && consumeAssignment(prefix))) {
            throw GeneralExpression{};
        }
        emitExpression(0);
        if (consumePrefix(source_, ".") && !trimLeading(source_).empty()) {
            throw GeneralExpression{};
        }
        if (!trimLeading(source_).empty()) {
            throw BootstrapSourceError("Unexpected text after expression");
        }
        bytecodes_.push_back(returnTop);

        // Allocate heap objects only after the whole expression has been accepted.
        return heap_.newCompiledMethod({}, materializeLiterals(heap_, objects_, literals_), bytecodes_);
    }

private:
    unsigned appendLiteral(LiteralValue literal) {
        const auto index = literals_.size();
        if (index >= 64) {
            throw BootstrapSourceError("Too many literals in bootstrap expression");
        }
        literals_.push_back(std::move(literal));
        return static_cast<unsigned>(index);
    }

    unsigned objectLiteral(LiteralValue literal) {
        const auto found = std::ranges::find(literals_, literal);
        return found == literals_.end() ? appendLiteral(std::move(literal))
                                        : static_cast<unsigned>(found - literals_.begin());
    }

    void emitPrimary(unsigned depth) {
        if (trimLeading(source_).starts_with('[')) {
            throw GeneralExpression{};
        }
        if (consumePrefix(source_, "(")) {
            emitExpression(depth + 1);
            if (!consumePrefix(source_, ")")) {
                throw BootstrapSourceError("Expected a closing parenthesis");
            }
            return;
        }

        if (consumePrefix(source_, "'")) {
            emitPushLiteral(bytecodes_, appendLiteral({readQuotedText(source_)}));
            return;
        }
        if (consumePrefix(source_, "#(")) {
            emitPushLiteral(bytecodes_, appendLiteral({readArrayLiteral(heap_, source_)}));
            return;
        }
        if (consumePrefix(source_, "#")) {
            emitPushLiteral(bytecodes_, objectLiteral({LiteralSymbol{readSymbolText(source_)}}));
            return;
        }
        if (consumePrefix(source_, "$")) {
            emitPushLiteral(bytecodes_, objectLiteral({readCharacterLiteral(heap_, source_)}));
            return;
        }

        const auto name = readIdentifier(source_);
        if (!name.empty()) {
            if (const auto constant = literalConstant(objects_, name); constant != Oop{}) {
                emitPushLiteral(bytecodes_, objectLiteral({constant}));
                return;
            }
            if (const auto association = heap_.findGlobalAssociation(name)) {
                emitPushLiteral(bytecodes_, objectLiteral({*association}), true);
                return;
            }
            if (const auto klass = heap_.findClass(name)) {
                emitPushLiteral(bytecodes_, objectLiteral({*klass}));
                return;
            }
            throw BootstrapSourceError("Expected a decimal SmallInteger literal");
        }

        emitPushLiteral(bytecodes_, appendLiteral({readIntegerLiteral(source_)}));
    }

    void emitUnary(unsigned depth) {
        emitPrimary(depth);
        while (true) {
            auto tail = source_;
            const auto name = readIdentifier(tail);
            if (name.empty() || tail.starts_with(':')) {
                return;
            }
            source_ = tail;
            emitSend(bytecodes_, objectLiteral(symbolLiteral(heap_, name)), 0);
        }
    }

    void emitIfTrue(unsigned depth) {
        constexpr auto missingBlock = "Expected a bracketed block after ifTrue:";
        if (!consumePrefix(source_, "[")) {
            throw BootstrapSourceError(missingBlock);
        }
        const auto block = trimLeading(source_);
        if (block.starts_with(']') || block.starts_with(':') || block.starts_with('^')) {
            throw GeneralExpression{};
        }
        constexpr std::size_t jumpSize = 2;
        const auto falseJump = bytecodes_.size();
        bytecodes_.resize(falseJump + jumpSize);
        emitExpression(depth + 1);
        if (trimLeading(source_).starts_with('.')) {
            throw GeneralExpression{};
        }
        if (!consumePrefix(source_, "]")) {
            throw BootstrapSourceError(missingBlock);
        }
        auto following = source_;
        if (consumePrefix(following, "ifFalse:")) {
            throw GeneralExpression{};
        }

        const auto endJump = bytecodes_.size();
        bytecodes_.resize(endJump + jumpSize);
        const auto falseStart = bytecodes_.size();
        emitPushLiteral(bytecodes_, objectLiteral({objects_.nilObject}));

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
        auto selector = readBinaryMessage(source_);
        while (!selector.empty()) {
            emitUnary(depth);
            emitSend(bytecodes_, objectLiteral(symbolLiteral(heap_, selector)), 1);
            selector = readBinaryMessage(source_);
        }
    }

    void emitExpression(unsigned depth) {
        if (depth >= 128) {
            throw BootstrapSourceError("Bootstrap expression is nested too deeply");
        }
        emitBinary(depth);
        if (consumePrefix(source_, "ifTrue:")) {
            emitIfTrue(depth);
        } else if (auto part = readKeywordPart(source_); !part.empty()) {
            std::string spelling;
            unsigned count = 0;
            do {
                spelling.append(part);
                emitBinary(depth);
                ++count;
                part = readKeywordPart(source_);
            } while (!part.empty());
            if (count > 31) {
                throw BootstrapSourceError("Unexpected text after expression");
            }
            emitSend(bytecodes_, objectLiteral(symbolLiteral(heap_, spelling)), count);
        }
        if (trimLeading(source_).starts_with(';')) {
            throw GeneralExpression{};
        }
    }

    Heap& heap_;
    const BootstrapObjects& objects_;
    std::string_view source_;
    std::vector<LiteralValue> literals_;
    std::vector<std::byte> bytecodes_;
};

} // namespace

Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                               std::string_view source) {
    try {
        return ExpressionCompiler{heap, objects, source}.compile();
    } catch (const GeneralExpression&) {
        // Do-its share the method compiler's statements and temporaries.
        return compileBootstrapMethod(heap, objects, {}, source, true).method;
    }
}

} // namespace st80
