#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <system_error>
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

void closeWhileTrueLoop(std::vector<std::byte>& bytecodes, std::size_t conditionStart,
                        std::size_t exitJump) {
    constexpr std::size_t jumpSize = 2;
    constexpr std::size_t longJumpBias = 4 * 256;
    const auto loopEnd = bytecodes.size() + jumpSize;
    const auto backDistance = loopEnd - conditionStart;
    if (backDistance > longJumpBias) {
        throw std::runtime_error("whileTrue: loop exceeds the Blue Book jump range");
    }

    // Both displacements start after their operands. The forward jump skips the back edge too.
    const auto exitDistance = loopEnd - (exitJump + jumpSize);
    bytecodes[exitJump] = encode(Opcode::longJumpIfFalse, static_cast<unsigned>(exitDistance >> 8));
    bytecodes[exitJump + 1] = static_cast<std::byte>(exitDistance & 0xFF);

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
        throw std::runtime_error("Expected a decimal SmallInteger literal");
    }

    const auto* literalEnd = literal.data() + literal.size();
    std::int64_t value{};
    const auto [end, error] = std::from_chars(literal.data(), literalEnd, value);
    if (error == std::errc::result_out_of_range) {
        throw std::runtime_error("SmallInteger literal out of range");
    }
    if (error != std::errc{} || end != literalEnd) {
        throw std::runtime_error("Expected a decimal SmallInteger literal");
    }
    return value;
}

Oop compileIfTrue(Heap& heap, const BootstrapObjects& objects, Oop condition,
                  std::string_view message) {
    constexpr std::string_view selector = "ifTrue:";
    if (!message.starts_with(selector)) {
        throw std::runtime_error("Expected ifTrue: after the Boolean literal");
    }

    const auto block = trim(message.substr(selector.size()));
    if (!block.starts_with('[') || !block.ends_with(']')) {
        throw std::runtime_error("Expected a bracketed block after ifTrue:");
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

BootstrapMethod installBootstrapMethod(Heap& heap, Oop method) {
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto selector = heap.newInstance({}, 0);
    heap.installMethod(klass, selector, method);
    return {receiver, selector};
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

BootstrapMethod loadBootstrapMethod(Heap& heap, const BootstrapObjects& objects,
                                    std::string_view source) {
    constexpr auto invalidMethod = "Expected a one-argument input method with an explicit return";
    if (readIdentifier(source).empty() || !source.starts_with(':')) {
        throw std::runtime_error(invalidMethod);
    }
    source.remove_prefix(1);
    const auto argument = readMethodArgument(source);
    if (argument.empty()) {
        throw std::runtime_error(invalidMethod);
    }

    std::vector<std::string_view> localNames;
    if (consumePrefix(source, "|")) {
        // The Blue Book method header can describe up to 31 slots, including the argument.
        constexpr unsigned maximumLocals = 30;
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

    std::vector<std::byte> bytecodes;
    std::vector<std::int64_t> loopConstants;
    constexpr unsigned equalitySelectorSlot = 1;
    const auto localSlot = [&](std::string_view name) {
        const auto found = std::ranges::find(localNames, name);
        if (found == localNames.end()) {
            throw std::runtime_error(invalidMethod);
        }
        return static_cast<unsigned>(found - localNames.begin()) + 1;
    };
    const auto emitExpression = [&](std::string_view& text, std::string_view name) {
        if (name == argument) {
            if (readIdentifier(text) != "nextByte") {
                throw std::runtime_error(invalidMethod);
            }
            bytecodes.insert(bytecodes.end(), {encode(Opcode::pushTemporary), encode(Opcode::sendUnary)});
            return;
        }
        emitTemporary(bytecodes, localSlot(name), Opcode::pushTemporary, 16, Opcode::extendedPush);
    };

    const auto emitStatement = [&](std::string_view& text, bool returns) {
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
        constexpr auto invalidLoop = "Expected [temporary = integer] whileTrue: [statements]";
        constexpr auto invalidBody = "Expected a period or closing bracket in whileTrue: body";
        const auto conditionEnd = source.find(']');
        if (conditionEnd == std::string_view::npos) {
            throw std::runtime_error(invalidLoop);
        }
        auto condition = source.substr(0, conditionEnd);
        source.remove_prefix(conditionEnd + 1);
        const auto name = readIdentifier(condition);
        if (name.empty() || !consumePrefix(condition, "=") ||
            !consumePrefix(source, "whileTrue:") || !consumePrefix(source, "[")) {
            throw std::runtime_error(invalidLoop);
        }

        const auto bodyEnd = source.find(']');
        if (bodyEnd == std::string_view::npos) {
            throw std::runtime_error(invalidBody);
        }
        auto body = trim(source.substr(0, bodyEnd));
        source.remove_prefix(bodyEnd + 1);

        // Keep the existing nextByte selector in slot zero, then reserve a slot for equality.
        const auto literalIndex = loopConstants.size() + equalitySelectorSlot + 1;
        if (literalIndex >= 64) {
            throw std::runtime_error("Too many literals in bootstrap method");
        }
        loopConstants.push_back(parseSmallInteger(trim(condition)));
        const auto conditionStart = bytecodes.size();
        emitTemporary(bytecodes, localSlot(name), Opcode::pushTemporary, 16, Opcode::extendedPush);
        if (literalIndex < 32) {
            bytecodes.push_back(encode(Opcode::pushLiteral, static_cast<unsigned>(literalIndex)));
        } else {
            bytecodes.insert(bytecodes.end(), {encode(Opcode::extendedPush),
                                               static_cast<std::byte>(0x80 | literalIndex)});
        }
        bytecodes.push_back(encode(Opcode::sendOne, equalitySelectorSlot));
        const auto exitJump = bytecodes.size();
        bytecodes.resize(exitJump + 2);

        while (!body.empty()) {
            emitStatement(body, false);
            if (!consumePrefix(body, ".") && !body.empty()) {
                throw std::runtime_error(invalidBody);
            }
            body = trim(body);
        }
        closeWhileTrueLoop(bytecodes, conditionStart, exitJump);
    };

    while (true) {
        const auto returns = consumePrefix(source, "^");
        if (!returns && consumePrefix(source, "[")) {
            emitWhileTrue();
        } else {
            emitStatement(source, returns);
        }

        const auto hasPeriod = consumePrefix(source, ".");
        if (returns) {
            if (!trim(source).empty()) {
                throw std::runtime_error(invalidMethod);
            }
            std::vector literals{objects.nextByteSelector};
            if (!loopConstants.empty()) {
                literals.push_back(objects.equalitySelector);
                for (const auto value : loopConstants) {
                    literals.push_back(heap.newSmallInteger(objects.smallIntegerClass, value));
                }
            }
            const auto method = heap.newCompiledMethod({}, literals, bytecodes, 0, localNames.size() + 1);
            return installBootstrapMethod(heap, method);
        }
        if (!hasPeriod) {
            throw std::runtime_error(invalidMethod);
        }
    }
}

Oop compileBootstrapExpression(Heap& heap, const BootstrapObjects& objects,
                               std::string_view source) {
    source = trim(source);
    const auto separator = std::min(source.find_first_of(whitespace), source.find('+'));
    const auto receiverLiteral = source.substr(0, separator);
    const auto message = separator == std::string_view::npos
        ? std::string_view{} : trim(source.substr(separator));

    if (receiverLiteral == "true" || receiverLiteral == "false") {
        const auto condition = receiverLiteral == "true" ? objects.trueObject : objects.falseObject;
        return compileIfTrue(heap, objects, condition, message);
    }

    const auto value = parseSmallInteger(receiverLiteral);
    if (message.starts_with('+')) {
        const auto argument = parseSmallInteger(trim(message.substr(1)));
        const auto receiver = heap.newSmallInteger(objects.smallIntegerClass, value);
        const auto operand = heap.newSmallInteger(objects.smallIntegerClass, argument);
        constexpr std::array bytecodes{
            encode(Opcode::pushLiteral, 0), encode(Opcode::pushLiteral, 1),
            encode(Opcode::sendOne, 2), returnTop,
        };
        return heap.newCompiledMethod({}, std::array{receiver, operand, objects.additionSelector},
                                      bytecodes);
    }

    if (!message.empty() && message != "yourself") {
        throw std::runtime_error("Expected yourself or + after the SmallInteger literal");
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
