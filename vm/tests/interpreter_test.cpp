#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "interpreter_test_support.hpp"
#include "primitives.hpp"
#include "test_runner.hpp"

#include <algorithm>
#include <array>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using st80::Heap;
using st80::Oop;
using st80::Opcode;
using st80::test::expectResult;
using st80::test::literalAt;
using st80::test::returnLiteral;
using st80::test::returnTop;
using st80::test::sendOneAndReturn;
using st80::test::sendOneAt;
using st80::test::sendUnaryAndReturn;
using st80::test::sendUnaryAt;

constexpr auto pushTemporary = static_cast<std::byte>(Opcode::pushTemporary);
constexpr auto pushReceiver = static_cast<std::byte>(Opcode::pushReceiver);
constexpr auto pushField = static_cast<std::byte>(Opcode::pushField);
constexpr auto extendedPush = static_cast<std::byte>(Opcode::extendedPush);
constexpr auto extendedSend = static_cast<std::byte>(Opcode::extendedSend);
constexpr auto doubleExtendedSend = static_cast<std::byte>(Opcode::doubleExtendedSend);
constexpr auto longJumpIfFalse = static_cast<std::byte>(Opcode::longJumpIfFalse);
constexpr auto popTop = static_cast<std::byte>(Opcode::popTop);

constexpr std::array returnArgument{pushTemporary, returnTop};
constexpr std::array returnReceiver{pushReceiver, returnTop};
constexpr std::array returnFirstField{pushField, returnTop};

// Match the exact error so a fixture cannot pass by failing at an earlier instruction.
template <typename HeapType>
void expectExecutionFailure(HeapType& heap, Oop method, std::string_view message) {
    try {
        static_cast<void>(st80::executeMethod(heap, method));
    } catch (const std::runtime_error& error) {
        if (error.what() == message) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected interpreter failure: " + std::string(message));
}

void expectFailure(Heap& heap, std::span<const std::byte> bytecodes, std::string_view message,
                   std::span<const Oop> literals = {}, std::size_t temporaryCount = 0) {
    const auto method = heap.newCompiledMethod({}, literals, bytecodes, 0, temporaryCount);
    expectExecutionFailure(heap, method, message);
}

void returnsSmallIntegerFromBlueBookLiteralBytecode() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto literal = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const std::array code{std::byte{0x20}, std::byte{0x7C}};
    const auto method = heap.newCompiledMethod({}, std::array{literal}, code);

    const auto result = st80::executeMethod(heap, method);
    if (result != literal || heap.classOf(result) != objects.smallIntegerClass ||
        heap.smallIntegerValue(result) != 42) {
        throw std::runtime_error("Expected Blue Book bytecode 20 7C to return literal 0 as SmallInteger 42");
    }
}

void pushesAndReturnsBlueBookConstants() {
    Heap heap;
    constexpr auto unavailable = "Bootstrap constant is unavailable";
    if (heap.smallIntegerConstant(0)) {
        throw std::runtime_error("An unbootstrapped heap must not have compact integer operands");
    }
    expectFailure(heap, std::array{std::byte{0x77}, returnTop}, unavailable);
    expectFailure(heap, std::array{std::byte{0x7B}}, unavailable);
    const auto objects = st80::bootstrap(heap);
    constexpr std::array booleanAndNilOpcodes{
        std::pair{std::byte{0x71}, std::byte{0x79}},
        std::pair{std::byte{0x72}, std::byte{0x7A}},
        std::pair{std::byte{0x73}, std::byte{0x7B}},
    };
    const std::array expected{objects.trueObject, objects.falseObject, objects.nilObject};
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const auto [push, returnConstant] = booleanAndNilOpcodes[index];
        const auto pushMethod = heap.newCompiledMethod({}, {}, std::array{push, returnTop});
        const auto returnMethod = heap.newCompiledMethod({}, {}, std::array{returnConstant});
        expectResult(heap, pushMethod, expected[index], "Compact push must use the bootstrap constant");
        expectResult(heap, returnMethod, expected[index], "Compact return must use the bootstrap constant");
    }

    for (int value = -1; value <= 2; ++value) {
        const auto operand = heap.smallIntegerConstant(value).value();
        const auto opcode = static_cast<std::byte>(0x75 + value);
        const auto method = heap.newCompiledMethod({}, {}, std::array{opcode, returnTop});
        expectResult(heap, method, operand, "Compact integer push must use the bootstrap handle on a read-only heap");
        if (heap.smallIntegerValue(operand) != value || heap.classOf(operand) != objects.smallIntegerClass) {
            throw std::runtime_error("Compact integer push must use the corresponding SmallInteger");
        }
    }
    if (heap.smallIntegerConstant(-2) || heap.smallIntegerConstant(3)) {
        throw std::runtime_error("Compact integer operands must be limited to -1 through 2");
    }
}

void returnsTopLiteral() {
    Heap heap;
    const auto first = heap.newInstance({}, 0);
    const auto second = heap.newInstance({}, 0);
    const std::array code{literalAt(0), literalAt(1), returnTop};
    const auto method = heap.newCompiledMethod({}, std::array{first, second}, code);

    expectResult(heap, method, second, "Expected the last pushed literal");
}

void discardsOnlyTopValue() {
    Heap heap;
    const auto first = heap.newInstance({}, 0);
    const auto second = heap.newInstance({}, 0);
    const std::array code{literalAt(0), literalAt(1), popTop, returnTop};
    const auto method = heap.newCompiledMethod({}, std::array{first, second}, code);

    expectResult(heap, method, first, "PopTop must leave the preceding value on the stack");
}

void duplicatesTopLiteralByIdentity() {
    Heap heap;
    const auto literal = heap.newInstance({}, 0);
    const std::array literals{literal};
    constexpr std::array returnOriginal{
        std::byte{0x20}, std::byte{0x88}, std::byte{0x87}, std::byte{0x7C},
    };
    constexpr std::array returnCopy{std::byte{0x20}, std::byte{0x88}, std::byte{0x7C}};

    const auto originalMethod = heap.newCompiledMethod({}, literals, returnOriginal);
    const auto copyMethod = heap.newCompiledMethod({}, literals, returnCopy);
    expectResult(heap, originalMethod, literal, "Popping the duplicate must leave the original literal");
    expectResult(heap, copyMethod, literal, "The duplicate must be the same Oop as the literal");
}

void jumpsOnlyForFalse() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto trueResult = heap.newInstance({}, 0);
    const auto falseResult = heap.newInstance({}, 0);

    // The low three bits encode one less than the two bytes of the fall-through path.
    const std::array code{
        literalAt(0), std::byte{0x99}, literalAt(1), returnTop, literalAt(2), returnTop,
    };
    const auto trueMethod = heap.newCompiledMethod(
        {}, std::array{objects.trueObject, trueResult, falseResult}, code);
    const auto falseMethod = heap.newCompiledMethod(
        {}, std::array{objects.falseObject, trueResult, falseResult}, code);

    expectResult(heap, trueMethod, trueResult, "A true condition must continue at the next instruction");
    expectResult(heap, falseMethod, falseResult, "A false condition must jump forward by the offset");
}

void jumpsWithLongConditionalOffset() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto fallThrough = heap.newInstance({}, 0);
    const auto target = heap.newInstance({}, 0);
    constexpr auto offset = 0x101;
    constexpr auto nextInstruction = 3;
    std::array<std::byte, nextInstruction + offset + 2> code{};
    code[0] = literalAt(0);
    code[1] = std::byte{0xAD};
    code[2] = std::byte{0x01};
    code[nextInstruction] = literalAt(1);
    code[nextInstruction + 1] = returnTop;
    code[nextInstruction + offset] = literalAt(2);
    code[nextInstruction + offset + 1] = returnTop;
    const auto method = heap.newCompiledMethod({}, std::array{objects.falseObject, fallThrough, target}, code);

    expectResult(heap, method, target, "The long jump must use both high and low offset bits");
}

void consumesConditionalJumpOperand() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto result = heap.newInstance({}, 0);
    const std::array code{
        literalAt(0), literalAt(1), longJumpIfFalse, std::byte{0}, returnTop,
    };

    for (const auto condition : std::array{objects.trueObject, objects.falseObject}) {
        const auto method = heap.newCompiledMethod({}, std::array{result, condition}, code);
        expectResult(heap, method, result, "JumpIfFalse must pop its condition on either path");
    }
}

void rejectsInvalidConditionalJumps() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const std::array jumpToNext{literalAt(0), longJumpIfFalse, std::byte{0}, returnTop};
    const std::array jumpToEnd{literalAt(0), std::byte{0x98}, returnTop};
    const std::array jumpPastEnd{literalAt(0), std::byte{0x99}, returnTop};

    expectFailure(heap, std::array{longJumpIfFalse}, "JumpIfFalse requires a jump offset");
    expectFailure(heap, std::array{longJumpIfFalse, std::byte{0}, returnTop},
                  "JumpIfFalse requires a condition on the stack");
    expectFailure(heap, jumpToEnd, "JumpIfFalse target out of range", std::array{objects.falseObject});
    expectFailure(heap, jumpPastEnd, "JumpIfFalse target out of range", std::array{objects.falseObject});
    expectFailure(heap, jumpToNext, "JumpIfFalse requires a Boolean condition", std::array{objects.nilObject});
    expectFailure(heap, jumpToNext, "JumpIfFalse requires a Boolean condition", std::array{Oop{}});
}

void jumpsBackwardsAndReturnsSmallInteger() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto answer = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto decoy = heap.newSmallInteger(objects.smallIntegerClass, 99);

    constexpr std::array code{
        std::byte{0x21}, std::byte{0x99}, // Skip the return of 42 on first entry.
        std::byte{0x20}, std::byte{0x7C}, // Return literal 0 at offset 2.
        std::byte{0xA3}, std::byte{0xFC}, // Jump from offset 6 back to offset 2.
        std::byte{0x22}, std::byte{0x7C}, // Fall-through would return 99.
    };
    const auto method = heap.newCompiledMethod({}, std::array{answer, objects.falseObject, decoy}, code);

    const auto result = st80::executeMethod(heap, method);
    if (result != answer || heap.classOf(result) != objects.smallIntegerClass ||
        heap.smallIntegerValue(result) != 42) {
        throw std::runtime_error("Expected a backward long jump to return SmallInteger 42");
    }
}

void jumpsForwardAndPreservesStack() {
    Heap heap;
    const auto answer = heap.newInstance({}, 0);
    const auto decoy = heap.newInstance({}, 0);
    constexpr std::array code{
        std::byte{0x20},
        std::byte{0xA4}, std::byte{0x02}, // Skip the decoy push and return.
        std::byte{0x21}, std::byte{0x7C},
        std::byte{0x7C},
    };
    const auto method = heap.newCompiledMethod({}, std::array{answer, decoy}, code);

    expectResult(heap, method, answer, "A forward long jump must leave the stack unchanged");
}

void jumpsForwardWithCompactAndTrueJumps() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array shortCode{std::byte{0x90}, std::byte{0x7A}, std::byte{0x79}};
    const auto shortMethod = heap.newCompiledMethod({}, {}, shortCode);
    expectResult(heap, shortMethod, objects.trueObject, "Short jump must skip the next byte");
    expectFailure(heap, std::array{std::byte{0x90}, returnTop}, "ShortJump target out of range");

    constexpr auto nextInstruction = 3;
    constexpr auto offset = 0x101;
    std::array<std::byte, nextInstruction + offset + 1> code{};
    code[0] = literalAt(0);
    code[1] = std::byte{0xA9};
    code[2] = std::byte{0x01};
    code[nextInstruction] = std::byte{0x79};
    code[nextInstruction + offset] = std::byte{0x7A};
    const auto jumps = heap.newCompiledMethod({}, std::array{objects.trueObject}, code);
    const auto fallsThrough = heap.newCompiledMethod({}, std::array{objects.falseObject}, code);
    expectResult(heap, jumps, objects.falseObject, "Long true jump must use the entire offset");
    expectResult(heap, fallsThrough, objects.trueObject, "Long true jump must fall through on false");
    expectFailure(heap, std::array{std::byte{0xA8}}, "JumpIfTrue requires a jump offset");

    constexpr std::array trueJump{literalAt(0), std::byte{0xA8}, std::byte{0}, returnTop};
    const auto impostor = heap.newBoolean(heap.classOf(objects.trueObject), true);
    expectFailure(heap, trueJump, "JumpIfTrue requires a Boolean condition", std::array{impostor});
    expectFailure(heap, trueJump, "ReturnTop requires a value on the stack", std::array{objects.trueObject});
}

void rejectsInvalidLongJumps() {
    Heap heap;
    constexpr auto targetOutOfRange = "LongJump target out of range";

    expectFailure(heap, std::array{std::byte{0xA4}}, "LongJump requires a jump offset");
    expectFailure(heap, std::array{std::byte{0xA3}, std::byte{0xFD}, returnTop}, targetOutOfRange);
    expectFailure(heap, std::array{std::byte{0xA4}, std::byte{0x01}, returnTop}, targetOutOfRange);
    expectFailure(heap, std::array{std::byte{0xA4}, std::byte{0x02}, returnTop}, targetOutOfRange);
}

void rejectsInvalidEntryBytecode() {
    Heap heap;
    const std::array literals{heap.newInstance({}, 0), heap.newInstance({}, 0)};

    expectFailure(heap, std::array{extendedPush}, "Extended push requires a descriptor");
    expectFailure(heap, std::array{extendedPush, std::byte{0xC0}}, "Literal index out of range");
    expectFailure(heap, std::array{literalAt(2), returnTop}, "Literal index out of range", literals);
    expectFailure(heap, returnArgument, "Temporary index out of range");
    expectFailure(heap, returnReceiver, "PushReceiver requires a receiver");
    expectFailure(heap, std::array{std::byte{0x78}}, "ReturnReceiver requires a receiver");
    expectFailure(heap, returnFirstField, "PushField requires a receiver");
    expectFailure(heap, std::array{popTop}, "PopTop requires a value on the stack");
    expectFailure(heap, std::array{std::byte{0x88}}, "DuplicateTop requires a value on the stack");
    expectFailure(heap, std::array{returnTop}, "ReturnTop requires a value on the stack");
    expectFailure(heap, std::array{std::byte{0x7e}}, "Unknown opcode");
    expectFailure(heap, std::array{literalAt(0)}, "Method ended without ReturnTop", literals);
}

void rejectsMalformedContextBytecodes() {
    Heap heap;
    constexpr auto pushContext = static_cast<std::byte>(Opcode::pushActiveContext);
    constexpr auto blockReturn = static_cast<std::byte>(Opcode::returnBlockTop);
    constexpr auto unavailable = "PushActiveContext requires a bootstrapped mutable heap";
    expectFailure(heap, std::array{pushContext, returnTop}, unavailable);
    expectFailure(heap, std::array{blockReturn}, "ReturnBlockTop requires a value in an active block");
    const auto objects = st80::bootstrap(heap);
    const auto caller = heap.newCompiledMethod({}, {}, std::array{pushContext, returnTop});
    expectExecutionFailure(std::as_const(heap), caller, unavailable);

    const auto blockCopy = heap.findSymbol("blockCopy:").value();
    const auto defaultCount = heap.newSmallIntegerFromSize(0);
    constexpr auto primitiveFailed = "Primitive failed";
    const auto expectBadCopy = [&](std::byte jump, std::byte displacement, Oop count) {
        const std::array code{pushContext, literalAt(1), sendOneAt(0), jump, displacement, blockReturn, returnTop};
        expectFailure(heap, code, primitiveFailed, std::array{blockCopy, count});
    };
    expectBadCopy(std::byte{0xA3}, std::byte{0x01}, defaultCount);
    expectBadCopy(std::byte{0xA8}, std::byte{0x01}, defaultCount);
    expectBadCopy(std::byte{0xA4}, std::byte{0x00}, defaultCount);
    expectBadCopy(std::byte{0xA4}, std::byte{0x02}, defaultCount);
    expectBadCopy(std::byte{0xA4}, std::byte{0x01}, objects.nilObject);
    expectBadCopy(std::byte{0xA4}, std::byte{0x01}, heap.newSmallInteger(objects.smallIntegerClass, -1));
    expectBadCopy(std::byte{0xA4}, std::byte{0x01}, heap.newSmallIntegerFromSize(32));

    const std::array validCopy{pushContext, literalAt(1), sendOneAt(0),
        std::byte{0xA4}, std::byte{0x01}, blockReturn, returnTop};
    const auto block = st80::executeMethod(heap, heap.newCompiledMethod({}, std::array{blockCopy, defaultCount}, validCopy));
    const auto value = heap.findSymbol("value").value();
    const auto invoke = heap.newCompiledMethod({}, std::array{block, value}, sendUnaryAndReturn);
    expectExecutionFailure(heap, invoke, "ReturnBlockTop requires a value in an active block");
    expectExecutionFailure(std::as_const(heap), invoke, primitiveFailed);
}

void rejectsBlockCopiesWithoutAnActiveContextAndCompleteBody() {
    Heap heap;
    static_cast<void>(st80::bootstrap(heap));
    constexpr auto pushContext = static_cast<std::byte>(Opcode::pushActiveContext);
    constexpr auto primitiveFailed = "Primitive failed";
    const auto blockCopy = heap.findSymbol("blockCopy:").value();
    const auto count = heap.smallIntegerConstant(0).value();
    const auto context = heap.instantiate(heap.findClass("MethodContext").value(), 0).value();
    const auto inactive = heap.newCompiledMethod({}, std::array{context, count, blockCopy}, sendOneAndReturn);
    expectExecutionFailure(heap, inactive, primitiveFailed);
    expectExecutionFailure(std::as_const(heap), inactive, primitiveFailed);

    // The send has an active context but no argument for blockCopy:.
    constexpr std::array noArgument{pushContext, sendUnaryAt(0), std::byte{0xA4}, std::byte{0x01},
                                    static_cast<std::byte>(Opcode::returnBlockTop), returnTop};
    expectFailure(heap, noArgument, primitiveFailed, std::array{blockCopy});
    // The jump has an operand but there are no bytes left for its block body.
    constexpr std::array noBody{pushContext, literalAt(1), sendOneAt(0), std::byte{0xA4}, std::byte{0x01}};
    expectFailure(heap, noBody, primitiveFailed, std::array{blockCopy, count});
}

void rejectsInvalidBlockActivationRecords() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto block = st80::executeMethod(heap, st80::compileBootstrapExpression(heap, objects, "[42]"));
    const auto value = heap.findSymbol("value").value();
    const auto call = heap.newCompiledMethod({}, std::array{block, value}, sendUnaryAndReturn);
    constexpr std::size_t argumentCountSlot = 3;
    constexpr std::size_t startPcSlot = 4;
    constexpr std::size_t homeSlot = 5;
    constexpr std::size_t methodSlot = 3;
    const auto blockFields = heap.fields(block);
    const auto homeFields = heap.fields(blockFields[homeSlot]);

    const auto expectInvalidField = [&](Oop& field, Oop invalid) {
        const auto original = field;
        field = invalid;
        expectExecutionFailure(heap, call, "Primitive failed");
        field = original;
    };
    expectInvalidField(blockFields[argumentCountSlot], objects.nilObject);
    expectInvalidField(blockFields[startPcSlot], objects.nilObject);
    expectInvalidField(blockFields[startPcSlot], heap.smallIntegerConstant(0).value());
    const auto methodSize = heap.bytecodes(homeFields[methodSlot]).size();
    expectInvalidField(blockFields[startPcSlot], heap.newSmallIntegerFromSize(methodSize + 1));
    expectInvalidField(blockFields[homeSlot], Oop{});
    expectInvalidField(blockFields[homeSlot], objects.nilObject);
    expectInvalidField(homeFields[methodSlot], objects.nilObject);

    const auto result = st80::executeMethod(heap, call);
    if (heap.smallIntegerValue(result) != 42) {
        throw std::runtime_error("A block must run after its original activation fields are restored");
    }
}

void rejectsInvalidBlockValueSends() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto block = st80::executeMethod(heap, st80::compileBootstrapExpression(heap, objects, "[42]"));
    const auto valueWithArguments = heap.findSymbol("valueWithArguments:").value();
    expectFailure(heap, sendUnaryAndReturn, "Primitive failed", std::array{block, valueWithArguments});
    expectFailure(heap, sendOneAndReturn, "Primitive failed",
                  std::array{block, objects.nilObject, valueWithArguments});

    const auto value = heap.findSymbol("value").value();
    const auto blockClass = heap.classOf(block);
    const auto blockPrimitive = heap.lookupMethod(blockClass, value).value();
    const auto receiverClass = heap.newClass("OrdinaryReceiver", {}, objects.objectClass);
    const auto receiver = heap.newInstance(receiverClass, 0);
    heap.installMethod(receiverClass, value, blockPrimitive);
    expectFailure(heap, sendUnaryAndReturn, "Primitive failed", std::array{receiver, value});
}

void clearsBlockActivationAfterRejectedReentry() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto block = st80::executeMethod(heap, st80::compileBootstrapExpression(
        heap, objects, "| block | block := [ :retry | retry ifTrue: [ block value: false ]. 42 ]. block"));
    const auto value = heap.findSymbol("value:").value();
    expectFailure(heap, sendOneAndReturn, "Primitive failed", std::array{block, objects.trueObject, value});
    const auto validCall = heap.newCompiledMethod({}, std::array{block, objects.falseObject, value}, sendOneAndReturn);
    const auto result = st80::executeMethod(heap, validCall);
    if (heap.smallIntegerValue(result) != 42) {
        throw std::runtime_error("A failed reentrant send must release the block for later calls");
    }
}

void initializesTemporariesToNilAndPopsStoredValue() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto initialized = heap.newCompiledMethod({}, {}, returnArgument, 0, 1);
    expectResult(heap, initialized, objects.nilObject, "An unread temporary must start at nil");

    const auto value = heap.newInstance({}, 0);
    constexpr std::array storeAndReturn{
        std::byte{0x10}, std::byte{0x20}, std::byte{0x68}, std::byte{0x7C},
    };
    const auto method = heap.newCompiledMethod({}, std::array{value}, storeAndReturn, 0, 1);
    expectResult(heap, method, objects.nilObject, "Store-and-pop must remove the stored value from the stack");
}

void rejectsInvalidTemporaryStores() {
    Heap heap;
    expectFailure(heap, std::array{std::byte{0x68}}, "Temporary index out of range");
    expectFailure(heap, std::array{std::byte{0x68}}, "StoreAndPopTemporary requires a value on the stack", {}, 1);
    expectFailure(heap, std::array{std::byte{0x82}}, "Extended store and pop requires a descriptor");
    expectFailure(heap, std::array{std::byte{0x82}, std::byte{0x80}}, "Unsupported extended store and pop type");
    expectFailure(heap, std::array{std::byte{0x81}}, "Extended store requires a descriptor");
    expectFailure(heap, std::array{std::byte{0x81}, std::byte{0x80}}, "Unsupported extended store type");
    expectFailure(heap, std::array{std::byte{0x81}, std::byte{0x40}}, "Store requires a value on the stack", {}, 1);
}

void storesExtendedTemporaryWithoutPopping() {
    Heap heap;
    const auto value = heap.newInstance({}, 0);
    constexpr std::array code{
        literalAt(0), std::byte{0x81}, std::byte{0x7F}, popTop, extendedPush, std::byte{0x7F}, returnTop,
    };
    const auto method = heap.newCompiledMethod({}, std::array{value}, code, 0, 64);
    expectResult(heap, method, value, "Extended store must leave the top value and write temporary 63");
}

void readsAndStoresLiteralVariables() {
    Heap heap;
    const auto binding = heap.newInstance({}, 2);
    const auto original = heap.newInstance({}, 0);
    const auto replacement = heap.newInstance({}, 0);
    heap.fields(binding)[1] = original;
    constexpr std::array readCompact{std::byte{0x40}, returnTop};
    constexpr std::array readExtended{extendedPush, std::byte{0xC0}, returnTop};
    const std::array literals{binding, replacement};
    const auto compact = heap.newCompiledMethod({}, literals, readCompact);
    const auto extended = heap.newCompiledMethod({}, literals, readExtended);
    expectResult(heap, compact, original, "Compact push must read the Association's value");
    expectResult(heap, extended, original, "Extended push must read the Association's value");

    constexpr std::array store{
        std::byte{0x40}, literalAt(1), std::byte{0x82}, std::byte{0xC0}, returnTop,
    };
    const auto storeMethod = heap.newCompiledMethod({}, literals, store);
    if (st80::executeMethod(heap, storeMethod) != original || heap.fields(binding)[1] != replacement) {
        throw std::runtime_error("Store-and-pop must replace the value and leave the earlier stack entry");
    }
    expectResult(heap, compact, replacement, "A later push must observe the stored literal variable");
    expectFailure(heap, readCompact, "Literal variable requires an association value", std::array{original});
    constexpr std::array badStore{literalAt(1), std::byte{0x82}, std::byte{0xC0}};
    expectFailure(heap, badStore, "Literal variable requires an association value", std::array{original, replacement});
    expectExecutionFailure(std::as_const(heap), storeMethod, "StoreLiteralVariable requires a mutable heap");
}

void storesReceiverFields() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 64);
    const auto value = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);
    constexpr std::array compact{pushReceiver, literalAt(0), std::byte{0x60}, returnTop};
    constexpr std::array extended{literalAt(0), std::byte{0x81}, std::byte{0x3F}, returnTop};
    heap.installMethod(klass, selector, heap.newCompiledMethod({}, std::array{value}, compact));
    if (st80::executeMethod(heap, caller) != receiver || heap.fields(receiver)[0] != value) {
        throw std::runtime_error("Compact store must pop the value into receiver field 0");
    }
    heap.installMethod(klass, selector, heap.newCompiledMethod({}, std::array{value}, extended));
    if (st80::executeMethod(heap, caller) != value || heap.fields(receiver)[63] != value) {
        throw std::runtime_error("Extended store must leave the value and write receiver field 63");
    }
    expectFailure(heap, std::array{std::byte{0x60}}, "StoreField requires a receiver");
    expectExecutionFailure(std::as_const(heap), caller, "StoreField requires a mutable heap");
    heap.installMethod(klass, selector, heap.newCompiledMethod({}, {}, std::array{std::byte{0x60}}));
    expectExecutionFailure(heap, caller, "Store requires a value on the stack");
}

void dispatchesOnCurrentReceiverClass() {
    Heap heap;
    const auto firstClass = heap.newInstance({}, 0);
    const auto secondClass = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(firstClass, 0);
    const auto firstResult = heap.newInstance({}, 0);
    const auto secondResult = heap.newInstance({}, 0);
    const auto firstMethod = heap.newCompiledMethod({}, std::array{firstResult}, returnLiteral);
    const auto secondMethod = heap.newCompiledMethod({}, std::array{secondResult}, returnLiteral);
    heap.installMethod(firstClass, selector, firstMethod);
    heap.installMethod(secondClass, selector, secondMethod);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);

    expectResult(heap, caller, firstResult, "Send must return the first class's method result");

    // Reuse the same caller and selector to isolate the effect of changing the receiver's class.
    heap.setClass(receiver, secondClass);
    expectResult(heap, caller, secondResult, "Send must use the receiver's current class");
}

void rejectsInvalidSends() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto selector = heap.newInstance({}, 0);
    const std::array literals{receiver, selector};

    expectFailure(heap, std::array{sendUnaryAt(2)}, "Literal index out of range", literals);
    expectFailure(heap, std::array{sendUnaryAt(0)},
                  "SendUnary requires a receiver on the stack", std::array{selector});
    expectFailure(heap, sendUnaryAndReturn, "Message not understood", literals);
    expectFailure(heap, std::array{literalAt(0), sendOneAt(1)},
                  "SendOne requires a receiver and an argument on the stack", literals);
}

void expectUnhandledMessage(Heap& heap, Oop message, Oop selector, std::span<const Oop> arguments) {
    if (heap.classOf(message) != heap.findClass("Message").value()) {
        throw std::runtime_error("Expected a Message as the argument of doesNotUnderstand:");
    }

    const auto selectorReader = heap.newCompiledMethod(
        {}, std::array{message, heap.findSymbol("selector").value()}, sendUnaryAndReturn);
    if (st80::executeMethod(heap, selectorReader) != selector) {
        throw std::runtime_error("The Message must expose the original selector Oop");
    }

    const auto argumentsReader = heap.newCompiledMethod(
        {}, std::array{message, heap.findSymbol("arguments").value()}, sendUnaryAndReturn);
    const auto array = st80::executeMethod(heap, argumentsReader);
    if (heap.classOf(array) != heap.findClass("Array").value() ||
        !std::ranges::equal(heap.fields(array), arguments)) {
        throw std::runtime_error("The Message's Array must contain the original arguments in order");
    }
}

void sendsDoesNotUnderstandWithTheOriginalMessage() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    st80::loadBootstrapClasses(heap, "Object subclass: #MessageRecorder.");
    static_cast<void>(st80::loadQualifiedBootstrapMethod(
        heap, objects, "MessageRecorder>>doesNotUnderstand: message ^message"));

    const auto caller = st80::compileBootstrapExpression(heap, objects, "MessageRecorder new unbekannt: 1");
    const auto literals = heap.literals(caller);
    const auto originalArgument = std::ranges::find_if(literals, [&](Oop candidate) {
        return heap.isSmallInteger(candidate) && heap.smallIntegerValue(candidate) == 1;
    });
    if (originalArgument == literals.end()) {
        throw std::runtime_error("The compiled send must contain its SmallInteger argument");
    }
    const auto message = st80::executeMethod(heap, caller);
    expectUnhandledMessage(heap, message, heap.findSymbol("unbekannt:").value(), std::array{*originalArgument});
}

void preservesTheReceiverAndStackOnAnUnhandledSend() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    st80::loadBootstrapClasses(
        heap, "Object subclass: #MessageRecorder instanceVariableNames: 'lastMessage'. "
              "MessageRecorder subclass: #InheritedMessageRecorder.");
    static_cast<void>(st80::loadQualifiedBootstrapMethod(
        heap, objects, "MessageRecorder>>doesNotUnderstand: message lastMessage := message. ^self"));

    const auto receiver = heap.instantiate(heap.findClass("InheritedMessageRecorder").value()).value();
    const auto unknownUnary = heap.internSymbol("unbekannt");
    const auto unary = heap.newCompiledMethod({}, std::array{receiver, unknownUnary}, sendUnaryAndReturn);
    if (st80::executeMethod(heap, unary) != receiver) {
        throw std::runtime_error("An inherited handler must receive the original receiver");
    }
    expectUnhandledMessage(heap, heap.fields(receiver).front(), unknownUnary, {});

    const auto first = heap.newSmallInteger(objects.smallIntegerClass, 1);
    const auto second = heap.newSmallInteger(objects.smallIntegerClass, 2);
    const auto saved = heap.newInstance({}, 0);
    const auto unknownKeyword = heap.internSymbol("unbekannt:weiter:");
    constexpr std::array code{
        literalAt(0), literalAt(1), literalAt(2), literalAt(3), std::byte{0xF4}, popTop, returnTop,
    };
    const auto multi = heap.newCompiledMethod({}, std::array{saved, receiver, first, second, unknownKeyword}, code);
    if (st80::executeMethod(heap, multi) != saved) {
        throw std::runtime_error("Popping the handler result must leave the preceding stack entry");
    }
    expectUnhandledMessage(heap, heap.fields(receiver).front(), unknownKeyword, std::array{first, second});
}

void startsUnhandledSuperSendsAtTheLexicalSuperclass() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    st80::loadBootstrapClasses(
        heap, "Object subclass: #BaseMessageRecorder instanceVariableNames: 'lastMessage'. "
              "BaseMessageRecorder subclass: #DerivedMessageRecorder.");
    static_cast<void>(st80::loadQualifiedBootstrapMethod(
        heap, objects, "BaseMessageRecorder>>doesNotUnderstand: message lastMessage := message. ^self"));
    static_cast<void>(st80::loadQualifiedBootstrapMethod(
        heap, objects, "DerivedMessageRecorder>>doesNotUnderstand: message ^nil"));
    const auto sendToSuper = st80::loadQualifiedBootstrapMethod(
        heap, objects, "DerivedMessageRecorder>>sendToSuper: argument ^super unbekannt: argument");

    const auto receiver = heap.instantiate(heap.findClass("DerivedMessageRecorder").value()).value();
    const auto argument = heap.newSmallInteger(objects.smallIntegerClass, 1);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, argument, sendToSuper}, sendOneAndReturn);
    if (st80::executeMethod(heap, caller) != receiver) {
        throw std::runtime_error("Unhandled super sends must start handler lookup at the superclass");
    }
    expectUnhandledMessage(heap, heap.fields(receiver).front(), heap.findSymbol("unbekannt:").value(),
                           std::array{argument});
}

void guardsAgainstAnUnusableDoesNotUnderstandHandler() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto klass = heap.newClass("NoMessageHandler", objects.classClass);
    const auto receiver = heap.newInstance(klass, 0);
    const auto unhandled = heap.internSymbol("unbekannt");
    const auto doesNotUnderstand = heap.findSymbol("doesNotUnderstand:").value();
    constexpr auto unknownSend = "Message not understood";

    expectFailure(heap, sendUnaryAndReturn, unknownSend, std::array{receiver, unhandled});
    expectFailure(heap, sendOneAndReturn, unknownSend, std::array{receiver, objects.nilObject, doesNotUnderstand});
    expectFailure(heap, sendUnaryAndReturn, unknownSend, std::array{objects.nilObject, objects.nilObject});
    expectFailure(heap, sendUnaryAndReturn, unknownSend, std::array{objects.nilObject, Oop{}});

    const auto readOnlyCaller = heap.newCompiledMethod(
        {}, std::array{objects.nilObject, unhandled}, sendUnaryAndReturn);
    expectExecutionFailure(std::as_const(heap), readOnlyCaller, unknownSend);
}

void rejectsMalformedExtendedSends() {
    Heap heap;

    expectFailure(heap, std::array{extendedSend}, "Send requires a descriptor");
    expectFailure(heap, std::array{doubleExtendedSend}, "Send requires an argument count");
    expectFailure(heap, std::array{doubleExtendedSend, std::byte{0}}, "Send requires a selector index");
    const std::array literals{heap.newInstance({}, 0)};
    expectFailure(heap, std::array{extendedSend, std::byte{0x40}},
                  "Send requires a receiver and all arguments on the stack", literals);
    expectFailure(heap, std::array{doubleExtendedSend, std::byte{2}, std::byte{0}},
                  "Send requires a receiver and all arguments on the stack", literals);
}

void sendsWithExtendedSelectorIndices() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto unarySelector = heap.newInstance({}, 0);
    const auto oneArgumentSelector = heap.newInstance({}, 0);
    const auto unaryMethod = heap.newCompiledMethod({}, {}, returnReceiver);
    const auto oneArgumentMethod = heap.newCompiledMethod({}, {}, returnArgument);
    heap.installMethod(klass, unarySelector, unaryMethod);
    heap.installMethod(klass, oneArgumentSelector, oneArgumentMethod);

    std::array<Oop, 256> literals{};
    literals[0] = receiver;
    literals[1] = argument;
    literals[30] = oneArgumentSelector;
    literals[31] = unarySelector;
    literals[254] = unarySelector;
    literals[255] = oneArgumentSelector;
    constexpr std::array packedUnary{literalAt(0), extendedSend, std::byte{0x1F}, returnTop};
    constexpr std::array packedOne{literalAt(0), literalAt(1), extendedSend, std::byte{0x3E}, returnTop};
    constexpr std::array doubleUnary{literalAt(0), doubleExtendedSend, std::byte{0}, std::byte{254}, returnTop};
    constexpr std::array doubleOne{
        literalAt(0), literalAt(1), doubleExtendedSend, std::byte{1}, std::byte{255}, returnTop,
    };

    const auto packedUnaryCaller = heap.newCompiledMethod({}, literals, packedUnary);
    const auto packedOneCaller = heap.newCompiledMethod({}, literals, packedOne);
    const auto doubleUnaryCaller = heap.newCompiledMethod({}, literals, doubleUnary);
    const auto doubleOneCaller = heap.newCompiledMethod({}, literals, doubleOne);
    expectResult(heap, packedUnaryCaller, receiver, "Packed send must read its unary selector from slot 31");
    expectResult(heap, packedOneCaller, argument, "Packed send must read one argument and selector slot 30");
    expectResult(heap, doubleUnaryCaller, receiver, "Double extended unary send must read selector slot 254");
    expectResult(heap, doubleOneCaller, argument, "Double extended send must read one argument and slot 255");
}

void sendsTwoOrMoreArguments() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto first = heap.newInstance({}, 0);
    const auto second = heap.newInstance({}, 0);
    const auto third = heap.newInstance({}, 0);
    const auto twoSelector = heap.newInstance({}, 0);
    const auto threeSelector = heap.newInstance({}, 0);
    const auto two = heap.newCompiledMethod({}, {}, std::array{std::byte{0x11}, returnTop});
    const auto three = heap.newCompiledMethod({}, {}, std::array{std::byte{0x12}, returnTop});
    heap.installMethod(klass, twoSelector, two);
    heap.installMethod(klass, threeSelector, three);

    constexpr std::array compact{literalAt(0), literalAt(1), literalAt(2), std::byte{0xF3}, returnTop};
    constexpr std::array extended{
        literalAt(0), literalAt(1), literalAt(2), literalAt(3), std::byte{0x83}, std::byte{0x64}, returnTop,
    };
    const auto compactCaller = heap.newCompiledMethod({}, std::array{receiver, first, second, twoSelector}, compact);
    const auto extendedCaller = heap.newCompiledMethod(
        {}, std::array{receiver, first, second, third, threeSelector}, extended);
    expectResult(heap, compactCaller, second, "Compact send must preserve its second argument");
    expectResult(heap, extendedCaller, third, "Extended send must preserve its third argument");
}

void dispatchesAllBlueBookSpecialSelectors() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    constexpr std::array<std::pair<std::string_view, unsigned>, 32> expected{{
        {"+", 1}, {"-", 1}, {"<", 1}, {">", 1},
        {"<=", 1}, {">=", 1}, {"=", 1}, {"~=", 1},
        {"*", 1}, {"/", 1}, {"\\\\", 1}, {"@", 1},
        {"bitShift:", 1}, {"//", 1}, {"bitAnd:", 1}, {"bitOr:", 1},
        {"at:", 1}, {"at:put:", 2}, {"size", 0}, {"next", 0},
        {"nextPut:", 1}, {"atEnd", 0}, {"==", 1}, {"class", 0},
        {"blockCopy:", 1}, {"value", 0}, {"value:", 1}, {"do:", 1},
        {"new", 0}, {"new:", 1}, {"x", 0}, {"y", 0},
    }};
    const std::array literals{receiver, argument};
    constexpr std::array missing{literalAt(0), std::byte{0xCF}, returnTop};
    expectFailure(heap, missing, "Message not understood", literals);
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const auto [spelling, argumentCount] = expected[index];
        const auto marker = heap.newInstance({}, 0);
        const auto selector = heap.internSymbol(spelling);
        heap.installMethod(klass, selector, heap.newCompiledMethod({}, std::array{marker}, returnLiteral));
        const auto result = spelling == "class" ? klass : marker;
        std::vector<std::byte> code{literalAt(0)};
        code.insert(code.end(), argumentCount, literalAt(1));
        code.insert(code.end(), {static_cast<std::byte>(0xB0 + index), returnTop});
        const auto method = heap.newCompiledMethod({}, literals, code);
        expectResult(heap, method, result, "The special-selector opcode must use the Blue Book selector and arity");
    }
}

void specialSelectorsUseAvailableFastPrimitives() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto forty = heap.newSmallInteger(objects.smallIntegerClass, 40);
    const auto two = heap.newSmallInteger(objects.smallIntegerClass, 2);
    const auto fortyTwo = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto decoy = heap.newCompiledMethod({}, std::array{objects.nilObject}, returnLiteral);
    heap.installMethod(objects.smallIntegerClass, objects.additionSelector, decoy);
    heap.installMethod(objects.smallIntegerClass, objects.identitySelector, decoy);
    constexpr std::array code{
        literalAt(0), literalAt(1), std::byte{0xB0},
        literalAt(2), std::byte{0xC6}, returnTop,
    };
    const auto method = heap.newCompiledMethod({}, std::array{forty, two, fortyTwo}, code);
    if (st80::executeMethod(heap, method) != objects.trueObject) {
        throw std::runtime_error("Special SmallInteger addition and identity must try their primitives before lookup");
    }
}

void startsSuperSendsAtTheLexicalSuperclass() {
    Heap heap;
    const auto root = heap.newClass("Root", {});
    const auto home = heap.newClass("Home", {}, root);
    const auto descendant = heap.newClass("Descendant", {}, home);
    const auto receiver = heap.newInstance(descendant, 0);
    const auto decoy = heap.newInstance({}, 0);
    const auto invoke = heap.newInstance({}, 0);
    const auto target = heap.newInstance({}, 0);
    const auto binding = heap.newInstance({}, 2);
    heap.fields(binding)[1] = home;
    heap.installMethod(root, target, heap.newCompiledMethod({}, {}, std::array{std::byte{0x78}}));
    heap.installMethod(home, target, heap.newCompiledMethod({}, std::array{decoy}, returnLiteral));

    const auto caller = heap.newCompiledMethod({}, std::array{receiver, invoke}, sendUnaryAndReturn);
    constexpr std::array packed{
        pushReceiver, std::byte{0x85}, std::byte{0}, returnTop,
    };
    constexpr std::array extended{
        pushReceiver, std::byte{0x86}, std::byte{0}, std::byte{40}, returnTop,
    };
    std::array<Oop, 42> literals{};
    literals[40] = target;
    literals[41] = binding;
    heap.installMethod(home, invoke, heap.newCompiledMethod({}, std::array{target, binding}, packed));
    expectResult(heap, caller, receiver, "An inherited method's super send must skip the home class");
    heap.installMethod(home, invoke, heap.newCompiledMethod({}, literals, extended));
    expectResult(heap, caller, receiver, "Double extended super send must read the selector and keep self");
}

void rejectsMalformedSuperSends() {
    Heap heap;
    const auto receiver = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto emptyBinding = heap.newInstance({}, 2);
    constexpr std::array code{literalAt(0), std::byte{0x85}, std::byte{1}, returnTop};
    expectFailure(heap, code, "Super send requires a method class association", std::array{receiver, selector});
    expectFailure(heap, code, "Super send requires a method class", std::array{receiver, selector, emptyBinding});
}

void yourselfReturnsEachReceiver() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto yourselfSelector = heap.newInstance({}, 0);
    const auto yourselfMethod = heap.newCompiledMethod({}, {}, returnReceiver);
    heap.installMethod(klass, yourselfSelector, yourselfMethod);

    const std::array receivers{heap.newInstance(klass, 0), heap.newInstance(klass, 0)};
    for (const auto receiver : receivers) {
        const auto caller = heap.newCompiledMethod(
            {}, std::array{receiver, yourselfSelector}, sendUnaryAndReturn);
        expectResult(heap, caller, receiver, "Yourself must return the receiver of each send");
    }
}

void passesTerminalInputToNestedSend() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto selector = heap.newInstance({}, 0);
    const std::array code{pushReceiver, sendUnaryAt(0), returnTop};
    const auto method = heap.newCompiledMethod({}, std::array{objects.nextByteSelector}, code);
    heap.installMethod(heap.classOf(objects.standardInput), selector, method);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{objects.standardInput, selector}, sendUnaryAndReturn);
    std::istringstream stream{"nested input\n"};
    const st80::TerminalInput input{stream, objects.smallIntegerClass, objects.nilObject};

    const auto byte = st80::executeMethod(heap, caller, input);
    if (heap.smallIntegerValue(byte) != 'n') {
        throw std::runtime_error("A nested send must use the caller's terminal input");
    }
}

void passesTerminalStreamsToNestedSends() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto selector = heap.newInstance({}, 0);
    constexpr std::array code{pushReceiver, literalAt(0), sendUnaryAt(1), sendOneAt(2), returnTop};
    const auto method = heap.newCompiledMethod(
        {}, std::array{objects.standardInput, objects.nextByteSelector, objects.nextPutByteSelector}, code);
    heap.installMethod(heap.classOf(objects.standardOutput), selector, method);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{objects.standardOutput, selector}, sendUnaryAndReturn);

    std::istringstream stream{"xy"};
    const st80::TerminalInput input{stream, objects.smallIntegerClass, objects.nilObject};
    std::ostringstream output;
    const auto result = st80::executeMethod(heap, caller, input, output);
    if (heap.smallIntegerValue(result) != 'x' || output.str() != "x" || stream.peek() != 'y') {
        throw std::runtime_error("Nested sends must share the caller's input and output streams");
    }
}

void readsUntilLineFeedOrEndOfInput() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto lineFeed = heap.newSmallInteger(objects.smallIntegerClass, 10);
    constexpr std::array code{
        std::byte{0x20}, std::byte{0x21}, std::byte{0xD2}, // Push the buffer and read the next byte.
        std::byte{0x88}, std::byte{0x23}, std::byte{0xE4}, // Test a copy with == nil.
        std::byte{0x9A}, // Skip the return if there is another byte.
        std::byte{0x87}, std::byte{0xD7}, std::byte{0x7C}, // Drop nil and return contents.
        std::byte{0x88}, std::byte{0x25}, std::byte{0xE6}, // Test a copy with = 10.
        std::byte{0x9A}, // Skip the return if the byte is not a line feed.
        std::byte{0x87}, std::byte{0xD7}, std::byte{0x7C}, // Drop the line feed and return contents.
        std::byte{0xE8}, std::byte{0x87}, // Send nextPutByte: and discard its result.
        std::byte{0xA3}, std::byte{0xEB}, // Jump back 21 bytes to the start.
    };
    using Traits = std::istringstream::traits_type;
    constexpr std::array cases{
        std::pair{"x\nrest", Traits::to_int_type('r')},
        std::pair{"x", Traits::eof()},
    };

    for (const auto& [source, expectedNext] : cases) {
        const auto buffer = heap.newByteWriteBuffer(objects.byteWriteBufferClass, objects.stringClass);
        const std::array literals{buffer, objects.standardInput, objects.nextByteSelector, objects.nilObject,
                                  objects.identitySelector, lineFeed, objects.equalitySelector,
                                  objects.contentsSelector, objects.nextPutByteSelector};
        const auto method = heap.newCompiledMethod({}, literals, code);
        std::istringstream stream{source};
        const st80::TerminalInput input{stream, objects.smallIntegerClass, objects.nilObject};

        const auto result = st80::executeMethod(heap, method, input);
        if (heap.classOf(result) != objects.stringClass || heap.stringValue(result) != "x") {
            throw std::runtime_error("Expected the loop to return the Smalltalk String x");
        }
        if (stream.peek() != expectedNext) {
            throw std::runtime_error("Expected the loop to stop reading at the line feed or end of input");
        }
    }
}

void valueReturnsEachReceiversFirstField() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto valueSelector = heap.newInstance({}, 0);
    const auto valueMethod = heap.newCompiledMethod({}, {}, returnFirstField);
    heap.installMethod(klass, valueSelector, valueMethod);

    const auto firstReceiver = heap.newInstance(klass, 1);
    const auto secondReceiver = heap.newInstance(klass, 1);
    const auto firstValue = heap.newInstance({}, 0);
    const auto secondValue = heap.newInstance({}, 0);
    heap.fields(firstReceiver)[0] = firstValue;
    heap.fields(secondReceiver)[0] = secondValue;

    const auto firstCaller = heap.newCompiledMethod(
        {}, std::array{firstReceiver, valueSelector}, sendUnaryAndReturn);
    const auto secondCaller = heap.newCompiledMethod(
        {}, std::array{secondReceiver, valueSelector}, sendUnaryAndReturn);
    expectResult(heap, firstCaller, firstValue, "Value must read field 0 of the first receiver");
    expectResult(heap, secondCaller, secondValue, "Value must read field 0 of the second receiver");
}

void rejectsInvalidFieldAccess() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 1);
    const auto selector = heap.newInstance({}, 0);
    const std::array literals{receiver, selector};

    const std::array outOfRangeCode{std::byte{0x01}, returnTop};
    const auto outOfRange = heap.newCompiledMethod({}, {}, outOfRangeCode);
    heap.installMethod(klass, selector, outOfRange);
    expectFailure(heap, sendUnaryAndReturn, "Field index out of range", literals);
}

void pushesExtendedLiteral() {
    Heap heap;
    const auto value = heap.newInstance({}, 0);
    std::array<Oop, 64> literals{};
    literals[63] = value;
    constexpr std::array code{extendedPush, std::byte{0xBF}, returnTop};
    const auto method = heap.newCompiledMethod({}, literals, code);

    expectResult(heap, method, value, "Extended literal push must read slot 63");
}

void pushesExtendedReceiverField() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 64);
    const auto value = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    heap.fields(receiver)[63] = value;
    constexpr std::array code{extendedPush, std::byte{0x3F}, returnTop};
    const auto method = heap.newCompiledMethod({}, {}, code);
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);

    expectResult(heap, caller, value, "Extended field push must read field 63 of the receiver");
}

void pushesExtendedArgument() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    constexpr std::array code{extendedPush, std::byte{0x40}, returnTop};
    const auto method = heap.newCompiledMethod({}, {}, code);
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, argument, selector}, sendOneAndReturn);

    expectResult(heap, caller, argument, "Extended argument push must read the first argument");
}

void passesArgumentToBytecode() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);

    // The callee has no literals. The echoed value must come from the caller's argument.
    const auto method = heap.newCompiledMethod({}, {}, returnArgument);
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{receiver, argument, selector}, sendOneAndReturn);

    expectResult(heap, caller, argument, "SendOne must return the argument read by the called method");
}

void replacesSendOperandsWithResult() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto method = heap.newCompiledMethod({}, {}, returnArgument);
    heap.installMethod(klass, selector, method);

    // The second send would have enough operands if the first send left either operand behind.
    const std::array code{literalAt(0), literalAt(1), sendOneAt(2), sendOneAt(2), returnTop};
    expectFailure(heap, code, "SendOne requires a receiver and an argument on the stack",
                  std::array{receiver, argument, selector});
}

void fallsBackForUnknownPrimitive() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto fallbackResult = heap.newInstance({}, 0);
    const auto method = heap.newCompiledMethod({}, std::array{fallbackResult}, returnLiteral, 999);
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);

    expectResult(heap, caller, fallbackResult, "An unknown primitive must fall back to bytecode");
}

void preservesArgumentForPrimitiveFallback() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto argument = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);

    // The argument makes the class primitive inapplicable. The fallback still needs to read it.
    const auto method = heap.newCompiledMethod(
        {}, {}, returnArgument, std::to_underlying(st80::Primitive::objectClass));
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{receiver, argument, selector}, sendOneAndReturn);

    expectResult(heap, caller, argument, "A failed primitive must preserve arguments for the fallback");
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"returnsSmallIntegerFromBlueBookLiteralBytecode", returnsSmallIntegerFromBlueBookLiteralBytecode},
        TestCase{"pushesAndReturnsBlueBookConstants", pushesAndReturnsBlueBookConstants},
        TestCase{"returnsTopLiteral", returnsTopLiteral},
        TestCase{"discardsOnlyTopValue", discardsOnlyTopValue},
        TestCase{"duplicatesTopLiteralByIdentity", duplicatesTopLiteralByIdentity},
        TestCase{"jumpsOnlyForFalse", jumpsOnlyForFalse},
        TestCase{"jumpsWithLongConditionalOffset", jumpsWithLongConditionalOffset},
        TestCase{"consumesConditionalJumpOperand", consumesConditionalJumpOperand},
        TestCase{"rejectsInvalidConditionalJumps", rejectsInvalidConditionalJumps},
        TestCase{"jumpsBackwardsAndReturnsSmallInteger", jumpsBackwardsAndReturnsSmallInteger},
        TestCase{"jumpsForwardAndPreservesStack", jumpsForwardAndPreservesStack},
        TestCase{"jumpsForwardWithCompactAndTrueJumps", jumpsForwardWithCompactAndTrueJumps},
        TestCase{"rejectsInvalidLongJumps", rejectsInvalidLongJumps},
        TestCase{"rejectsInvalidEntryBytecode", rejectsInvalidEntryBytecode},
        TestCase{"rejectsMalformedContextBytecodes", rejectsMalformedContextBytecodes},
        TestCase{"rejectsBlockCopiesWithoutAnActiveContextAndCompleteBody", rejectsBlockCopiesWithoutAnActiveContextAndCompleteBody},
        TestCase{"rejectsInvalidBlockActivationRecords", rejectsInvalidBlockActivationRecords},
        TestCase{"rejectsInvalidBlockValueSends", rejectsInvalidBlockValueSends},
        TestCase{"clearsBlockActivationAfterRejectedReentry", clearsBlockActivationAfterRejectedReentry},
        TestCase{"initializesTemporariesToNilAndPopsStoredValue", initializesTemporariesToNilAndPopsStoredValue},
        TestCase{"rejectsInvalidTemporaryStores", rejectsInvalidTemporaryStores},
        TestCase{"storesExtendedTemporaryWithoutPopping", storesExtendedTemporaryWithoutPopping},
        TestCase{"readsAndStoresLiteralVariables", readsAndStoresLiteralVariables},
        TestCase{"storesReceiverFields", storesReceiverFields},
        TestCase{"dispatchesOnCurrentReceiverClass", dispatchesOnCurrentReceiverClass},
        TestCase{"rejectsInvalidSends", rejectsInvalidSends},
        TestCase{"sendsDoesNotUnderstandWithTheOriginalMessage", sendsDoesNotUnderstandWithTheOriginalMessage},
        TestCase{"preservesTheReceiverAndStackOnAnUnhandledSend", preservesTheReceiverAndStackOnAnUnhandledSend},
        TestCase{"startsUnhandledSuperSendsAtTheLexicalSuperclass", startsUnhandledSuperSendsAtTheLexicalSuperclass},
        TestCase{"guardsAgainstAnUnusableDoesNotUnderstandHandler", guardsAgainstAnUnusableDoesNotUnderstandHandler},
        TestCase{"rejectsMalformedExtendedSends", rejectsMalformedExtendedSends},
        TestCase{"sendsWithExtendedSelectorIndices", sendsWithExtendedSelectorIndices},
        TestCase{"sendsTwoOrMoreArguments", sendsTwoOrMoreArguments},
        TestCase{"dispatchesAllBlueBookSpecialSelectors", dispatchesAllBlueBookSpecialSelectors},
        TestCase{"specialSelectorsUseAvailableFastPrimitives", specialSelectorsUseAvailableFastPrimitives},
        TestCase{"startsSuperSendsAtTheLexicalSuperclass", startsSuperSendsAtTheLexicalSuperclass},
        TestCase{"rejectsMalformedSuperSends", rejectsMalformedSuperSends},
        TestCase{"yourselfReturnsEachReceiver", yourselfReturnsEachReceiver},
        TestCase{"passesTerminalInputToNestedSend", passesTerminalInputToNestedSend},
        TestCase{"passesTerminalStreamsToNestedSends", passesTerminalStreamsToNestedSends},
        TestCase{"readsUntilLineFeedOrEndOfInput", readsUntilLineFeedOrEndOfInput},
        TestCase{"valueReturnsEachReceiversFirstField", valueReturnsEachReceiversFirstField},
        TestCase{"rejectsInvalidFieldAccess", rejectsInvalidFieldAccess},
        TestCase{"pushesExtendedLiteral", pushesExtendedLiteral},
        TestCase{"pushesExtendedReceiverField", pushesExtendedReceiverField},
        TestCase{"pushesExtendedArgument", pushesExtendedArgument},
        TestCase{"passesArgumentToBytecode", passesArgumentToBytecode},
        TestCase{"replacesSendOperandsWithResult", replacesSendOperandsWithResult},
        TestCase{"fallsBackForUnknownPrimitive", fallsBackForUnknownPrimitive},
        TestCase{"preservesArgumentForPrimitiveFallback", preservesArgumentForPrimitiveFallback},
    };
    return st80::test::runTests(argc, argv, cases);
}
