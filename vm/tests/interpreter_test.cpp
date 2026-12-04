#include "interpreter.hpp"

#include <array>
#include <stdexcept>
#include <string_view>

using st80::Opcode;

int main() {
    st80::Heap heap;
    const auto first = heap.newInstance({}, 0);
    const auto second = heap.newInstance({}, 0);
    const std::array literals{first, second};
    const auto push = static_cast<std::byte>(Opcode::pushLiteral);
    const auto ret = static_cast<std::byte>(Opcode::returnTop);

    const std::array code{push, std::byte{0}, push, std::byte{1}, ret};
    const auto method = heap.newCompiledMethod({}, literals, code);
    if (st80::executeMethod(heap, method) != second) {
        throw std::runtime_error("Expected the last pushed literal");
    }

    // Match the exact error so a fixture cannot pass by failing at an earlier instruction.
    const auto expectFailure = [&](std::span<const std::byte> bytecodes, std::string_view message,
                                   std::span<const st80::Oop> methodLiterals = {}) {
        const auto invalidMethod = heap.newCompiledMethod({}, methodLiterals, bytecodes);
        try {
            static_cast<void>(st80::executeMethod(heap, invalidMethod));
        } catch (const std::runtime_error& error) {
            if (error.what() == message) {
                return;
            }
            throw;
        }
        throw std::runtime_error("Malformed bytecode was accepted");
    };

    expectFailure(std::array{push}, "PushLiteral requires a literal index");
    expectFailure(std::array{push, std::byte{2}, ret}, "Literal index out of range", literals);
    expectFailure(std::array{ret}, "ReturnTop requires a value on the stack");
    expectFailure(std::array{std::byte{0xff}}, "Unknown opcode");
    expectFailure(std::array{push, std::byte{0}}, "Method ended without ReturnTop", literals);

    const auto send = static_cast<std::byte>(Opcode::sendUnary);
    const auto firstClass = heap.newInstance({}, 0);
    const auto secondClass = heap.newInstance({}, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(firstClass, 0);
    const std::array sendCode{push, std::byte{0}, send, std::byte{1}, ret};
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendCode);
    const std::array returnLiteral{push, std::byte{0}, ret};
    const auto firstMethod = heap.newCompiledMethod({}, std::array{first}, returnLiteral);
    heap.installMethod(firstClass, selector, firstMethod);
    heap.installMethod(secondClass, selector, method);

    if (st80::executeMethod(heap, caller) != first) {
        throw std::runtime_error("Send must return the first class's method result");
    }
    // Reuse the same caller and selector to isolate the effect of changing the receiver's class.
    heap.setClass(receiver, secondClass);
    if (st80::executeMethod(heap, caller) != second) {
        throw std::runtime_error("Send must use the receiver's current class");
    }

    expectFailure(std::array{send}, "SendUnary requires a selector index");
    expectFailure(std::array{send, std::byte{0}}, "SendUnary requires a receiver on the stack",
                  std::array{selector});
    expectFailure(sendCode, "Message not understood", std::array{receiver, first});

    const auto sendOne = static_cast<std::byte>(Opcode::sendOne);
    const auto pushArgument = static_cast<std::byte>(Opcode::pushArgument);
    const auto argumentSelector = heap.newInstance({}, 0);

    // The callee has no literals. The echoed value must come from the caller's argument.
    const std::array returnArgument{pushArgument, std::byte{0}, ret};
    const auto echoMethod = heap.newCompiledMethod({}, {}, returnArgument);
    heap.installMethod(secondClass, argumentSelector, echoMethod);

    const std::array sendArgument{push, std::byte{0}, push, std::byte{1},
                                  sendOne, std::byte{2}, ret};
    const std::array echoLiterals{receiver, first, argumentSelector};
    const auto echoCaller = heap.newCompiledMethod({}, echoLiterals, sendArgument);
    if (st80::executeMethod(heap, echoCaller) != first) {
        throw std::runtime_error("SendOne must return the argument read by the called method");
    }

    expectFailure(std::array{pushArgument}, "PushArgument requires an argument index");
    expectFailure(returnArgument, "Argument index out of range");
    expectFailure(std::array{sendOne}, "SendOne requires a selector index");
    expectFailure(std::array{push, std::byte{0}, sendOne, std::byte{2}},
                  "SendOne requires a receiver and an argument on the stack", echoLiterals);

    // The second send would have enough operands if the first send left either operand behind.
    const std::array consecutiveSends{push, std::byte{0}, push, std::byte{1},
                                      sendOne, std::byte{2}, sendOne, std::byte{2}, ret};
    expectFailure(consecutiveSends, "SendOne requires a receiver and an argument on the stack",
                  echoLiterals);

    const auto classSelector = heap.newInstance({}, 0);
    const auto classCaller = heap.newCompiledMethod({}, std::array{receiver, classSelector}, sendCode);

    // Give the fallback a distinct return value so the test can tell which path ran.
    const auto classMethod = heap.newCompiledMethod({}, std::array{first}, returnLiteral, 111);
    heap.installMethod(secondClass, classSelector, classMethod);
    if (st80::executeMethod(heap, classCaller) != secondClass) {
        throw std::runtime_error("Primitive 111 must return the receiver's class");
    }

    const auto unknownPrimitive = heap.newCompiledMethod({}, std::array{first}, returnLiteral, 999);
    heap.installMethod(secondClass, classSelector, unknownPrimitive);
    if (st80::executeMethod(heap, classCaller) != first) {
        throw std::runtime_error("An unknown primitive must fall back to bytecode");
    }

    // The argument makes primitive 111 inapplicable. The fallback still needs to read it.
    const auto classWithArgument = heap.newCompiledMethod({}, {}, returnArgument, 111);
    heap.installMethod(secondClass, argumentSelector, classWithArgument);
    if (st80::executeMethod(heap, echoCaller) != first) {
        throw std::runtime_error("A failed primitive must preserve arguments for the fallback");
    }
}
