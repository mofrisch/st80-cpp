#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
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

void emitSend(std::vector<std::byte>& bytecodes, unsigned selectorIndex, unsigned argumentCount) {
    if (selectorIndex < 16) {
        bytecodes.push_back(encode(Opcode::sendUnary, (argumentCount << 4) | selectorIndex));
    } else if (selectorIndex < 32) {
        bytecodes.insert(bytecodes.end(), {encode(Opcode::extendedSend),
                                           static_cast<std::byte>((argumentCount << 5) | selectorIndex)});
    } else {
        bytecodes.insert(bytecodes.end(), {encode(Opcode::doubleExtendedSend),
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

bool consumePrefix(std::string_view& source, std::string_view prefix) {
    source = trim(source);
    if (!source.starts_with(prefix)) {
        return false;
    }
    source.remove_prefix(prefix.size());
    return true;
}

std::string_view readIdentifier(std::string_view& source) {
    constexpr std::string_view characters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    constexpr std::string_view digits = "0123456789";
    source = trim(source);
    if (source.empty() || digits.contains(source.front())) {
        return {};
    }
    const auto identifier = source.substr(0, source.find_first_not_of(characters));
    source.remove_prefix(identifier.size());
    return identifier;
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

Oop compileIfTrue(Heap& heap, const BootstrapObjects& objects, Oop condition,
                  std::string_view message) {
    constexpr std::string_view selector = "ifTrue:";
    if (!message.starts_with(selector)) {
        throw BootstrapSourceError("Expected ifTrue: after the Boolean literal");
    }

    const auto block = trim(message.substr(selector.size()));
    if (!block.starts_with('[') || !block.ends_with(']')) {
        throw BootstrapSourceError("Expected a bracketed block after ifTrue:");
    }
    const auto value = parseSmallInteger(trim(block.substr(1, block.size() - 2)));
    const auto result = heap.newSmallInteger(objects.smallIntegerClass, value);

    // The short jump encodes the number of skipped bytes minus one.
    constexpr unsigned trueBranchLength = 2; // One literal push and one return.
    constexpr std::array bytecodes{
        encode(Opcode::pushLiteral, 0), encode(Opcode::jumpIfFalse, trueBranchLength - 1),
        encode(Opcode::pushLiteral, 1), returnTop,
        encode(Opcode::pushLiteral, 2), returnTop,
    };
    return heap.newCompiledMethod({}, std::array{condition, result, objects.nilObject}, bytecodes);
}

Oop installOnClass(Heap& heap, Oop klass, Oop method, Oop selector) {
    if (selector == Oop{}) {
        selector = heap.newInstance({}, 0);
    }
    heap.installMethod(klass, selector, method);
    return selector;
}

BootstrapMethod installBootstrapMethod(Heap& heap, Oop method, Oop selector = {}) {
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    return {receiver, installOnClass(heap, klass, method, selector)};
}

} // namespace

BootstrapScanner loadBootstrapScanner(Heap& heap, const BootstrapObjects& objects,
                                     std::string_view source) {
    constexpr auto invalidMethod = "Expected firstByteOf: with an argument and a byteAt: return";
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

    const auto scanner = installBootstrapMethod(heap, method);
    return {scanner.receiver, scanner.selector};
}

namespace {

struct CompiledBootstrapMethod {
    Oop method;
    Oop selector;
};

using SelectorBinding = std::pair<std::string_view, Oop>;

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

CompiledBootstrapMethod compileBootstrapMethod(Heap& heap, const BootstrapObjects& objects, std::string_view source) {
    constexpr auto invalidMethod = "Expected a unary or one-argument bootstrap method with a return";
    source = trim(source);
    const auto methodSource = source;
    const std::array binarySelectors{
        SelectorBinding{"==", objects.identitySelector},
        SelectorBinding{"=", objects.equalitySelector},
        SelectorBinding{"<", objects.lessThanSelector},
        SelectorBinding{"+", objects.additionSelector},
        SelectorBinding{"-", objects.subtractionSelector},
        SelectorBinding{"//", objects.floorDivideSelector},
        SelectorBinding{"\\\\", objects.moduloSelector},
    };
    auto spelling = readIdentifier(source);
    Oop binarySelector;
    bool expectsArgument = true;
    if (spelling.empty()) {
        const auto binding = std::ranges::find_if(binarySelectors, [&](const auto& entry) {
            return source.starts_with(entry.first);
        });
        if (binding == binarySelectors.end()) {
            throw std::runtime_error(invalidMethod);
        }
        source.remove_prefix(binding->first.size());
        binarySelector = binding->second;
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

    // Methods that call one another share the selector supplied by the bootstrap.
    const std::array installedSelectors{
        SelectorBinding{"yourself", objects.yourselfSelector},
        SelectorBinding{"printDigitOn:", objects.printDigitOnSelector},
        SelectorBinding{"printOn:", objects.printOnSelector},
        SelectorBinding{"printNegativeOn:", objects.printNegativeOnSelector},
        SelectorBinding{"readLineFrom:", objects.readLineFromSelector},
        SelectorBinding{"printString", objects.printStringSelector},
        SelectorBinding{"writeString:", objects.writeStringSelector},
        SelectorBinding{"printResultOf:", objects.printResultOfSelector},
    };
    const auto installed = std::ranges::find(installedSelectors, spelling, &SelectorBinding::first);
    const auto selector = installed == installedSelectors.end() ? binarySelector : installed->second;
    const auto primitive = readPrimitiveNumber(source);
    if (primitive != 0 && trim(source).empty()) {
        return {heap.newCompiledMethod({}, {}, {}, primitive, localNames.size() + argumentCount), selector};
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
        if (argumentCount == 1 && name == argument) {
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
        std::string literal;
        while (true) {
            const auto quote = text.find('\'');
            if (quote == std::string_view::npos) {
                throw std::runtime_error("Unterminated String literal");
            }
            literal.append(text.substr(0, quote));
            text.remove_prefix(quote + 1);
            if (!text.starts_with('\'')) {
                break;
            }
            // Two consecutive quotes represent one quote inside a Smalltalk string.
            literal += '\'';
            text.remove_prefix(1);
        }
        const auto index = appendLiteral({});
        stringLiterals.emplace_back(index, std::move(literal));
        emitPushLiteral(bytecodes, index);
    };
    const std::array arithmeticSelectors{
        SelectorBinding{"+", objects.additionSelector},
        SelectorBinding{"-", objects.subtractionSelector},
        SelectorBinding{"//", objects.floorDivideSelector},
        SelectorBinding{"\\\\", objects.moduloSelector},
    };
    const auto emitArithmetic = [&](std::string_view& text) {
        for (const auto& [spelling, selector] : arithmeticSelectors) {
            if (consumePrefix(text, spelling)) {
                const auto index = objectLiteral(selector);
                const auto argumentName = readIdentifier(text);
                if (argumentName.empty()) {
                    emitNextInteger(text);
                } else {
                    emitVariable(argumentName);
                }
                emitSend(bytecodes, index, 1);
                return true;
            }
        }
        return false;
    };
    const auto emitNextPutByte = [&](std::string_view& text) {
        emitLocal(readIdentifier(text));
        emitSend(bytecodes, objectLiteral(objects.nextPutByteSelector), 1);
    };
    const std::array unaryLocalSelectors{
        SelectorBinding{"contents", objects.contentsSelector},
        SelectorBinding{"evaluate", objects.evaluateSelector},
        SelectorBinding{"printString", objects.printStringSelector},
    };
    const std::array printSelectors{
        SelectorBinding{"printDigitOn", objects.printDigitOnSelector},
        SelectorBinding{"printOn", objects.printOnSelector},
        SelectorBinding{"printNegativeOn", objects.printNegativeOnSelector},
        SelectorBinding{"writeString", objects.writeStringSelector},
        SelectorBinding{"printResultOf", objects.printResultOfSelector},
    };
    const auto emitPrint = [&](std::string_view selector, std::string_view& text) {
        const auto binding = std::ranges::find(printSelectors, selector, &SelectorBinding::first);
        if (binding == printSelectors.end() || !consumePrefix(text, ":")) {
            return false;
        }
        emitVariable(readIdentifier(text));
        emitSend(bytecodes, objectLiteral(binding->second), 1);
        return true;
    };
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
        } else if (name == "self") {
            bytecodes.push_back(encode(Opcode::pushReceiver));
            if (emitArithmetic(text)) {
                return;
            }
            const auto selector = readIdentifier(text);
            if (selector.empty()) {
                return;
            } else if (selector == "contents") {
                emitSend(bytecodes, objectLiteral(objects.contentsSelector), 0);
            } else if (selector == "nextPutByte" && consumePrefix(text, ":")) {
                emitNextPutByte(text);
            } else if (!emitPrint(selector, text)) {
                throw std::runtime_error(invalidMethod);
            }
        } else if (name == argument) {
            bytecodes.push_back(encode(Opcode::pushTemporary));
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
            } else if (!selector.empty()) {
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
            if (!emitArithmetic(text)) {
                auto tail = text;
                const auto selector = readIdentifier(tail);
                const auto unary = std::ranges::find(unaryLocalSelectors, selector, &SelectorBinding::first);
                if (unary != unaryLocalSelectors.end()) {
                    text = tail;
                    emitSend(bytecodes, objectLiteral(unary->second), 0);
                } else if (selector == "readLineFrom" && consumePrefix(tail, ":")) {
                    text = tail;
                    emitVariable(readIdentifier(text));
                    emitSend(bytecodes, objectLiteral(objects.readLineFromSelector), 1);
                } else if (emitPrint(selector, tail)) {
                    text = tail;
                }
            }
        }
    };

    const auto emitIntegerComparison = [&](std::string_view name, std::string_view operand, Oop selector) {
        const auto index = objectLiteral(selector);
        if (name == "self") {
            bytecodes.push_back(encode(Opcode::pushReceiver));
        } else {
            emitLocal(name);
        }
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
            if (trim(condition) != "nil") {
                throw std::runtime_error(invalidGuard);
            }
            emitLocal(tested);
            emitPushLiteral(bytecodes, objectLiteral(objects.nilObject));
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
    return {heap.newCompiledMethod({}, literals, bytecodes, primitive, localNames.size() + argumentCount), selector};
}

} // namespace

BootstrapMethod loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                    std::string_view source) {
    const auto [method, selector] = compileBootstrapMethod(heap, objects, source);
    return installBootstrapMethod(heap, method, selector);
}

Oop loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects, Oop klass,
                        std::string_view source) {
    const auto [method, selector] = compileBootstrapMethod(heap, objects, source);
    return installOnClass(heap, klass, method, selector);
}

Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                               std::string_view source) {
    source = trim(source);
    const auto separator = std::min(source.find_first_of(whitespace), source.find_first_of("+-", 1));
    const auto receiverLiteral = source.substr(0, separator);
    const auto message = separator == std::string_view::npos
        ? std::string_view{} : trim(source.substr(separator));

    if (receiverLiteral == "true" || receiverLiteral == "false") {
        const auto condition = receiverLiteral == "true" ? objects.trueObject : objects.falseObject;
        return compileIfTrue(heap, objects, condition, message);
    }

    const auto value = parseSmallInteger(receiverLiteral);
    if (message.starts_with('+') || message.starts_with('-')) {
        const auto argument = parseSmallInteger(trim(message.substr(1)));
        const auto receiver = heap.newSmallInteger(objects.smallIntegerClass, value);
        const auto operand = heap.newSmallInteger(objects.smallIntegerClass, argument);
        constexpr std::array bytecodes{
            encode(Opcode::pushLiteral, 0), encode(Opcode::pushLiteral, 1),
            encode(Opcode::sendOne, 2), returnTop,
        };
        const auto selector = message.front() == '+' ? objects.additionSelector : objects.subtractionSelector;
        return heap.newCompiledMethod({}, std::array{receiver, operand, selector},
                                      bytecodes);
    }

    if (!message.empty() && message != "yourself") {
        throw BootstrapSourceError("Expected yourself, + or - after the SmallInteger literal");
    }
    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, value);
    if (message.empty()) {
        constexpr std::array bytecodes{encode(Opcode::pushLiteral, 0), returnTop};
        return heap.newCompiledMethod({}, std::array{integer}, bytecodes);
    }

    constexpr std::array bytecodes{encode(Opcode::pushLiteral, 0), encode(Opcode::sendUnary, 1), returnTop};
    return heap.newCompiledMethod({}, std::array{integer, objects.yourselfSelector}, bytecodes);
}

} // namespace st80
