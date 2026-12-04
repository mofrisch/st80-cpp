#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter_test_support.hpp"
#include "test_runner.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using st80::Heap;
using st80::test::expectResult;
using st80::test::returnLiteral;
using st80::test::sendOneAndReturn;
using st80::test::sendUnaryAndReturn;

void compilesSmallIntegerYourself() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, "42 yourself");
    const auto literals = heap.literals(method);

    if (!std::ranges::equal(heap.bytecodes(method), sendUnaryAndReturn)) {
        throw std::runtime_error("Expected bytecode for a unary send to the integer literal");
    }
    if (literals.size() != 2 || heap.smallIntegerValue(literals[0]) != 42 ||
        literals[1] != objects.yourselfSelector) {
        throw std::runtime_error("Expected 42 and the bootstrap yourself selector as literals");
    }
    expectResult(heap, method, literals[0], "Compiled 42 yourself must return literal 0 by identity");
}

void compilesBootstrapIntegerLiteral() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, " \t-42 \r\n");
    const auto literals = heap.literals(method);

    if (!std::ranges::equal(heap.bytecodes(method), returnLiteral) || literals.size() != 1 ||
        heap.smallIntegerValue(literals[0]) != -42) {
        throw std::runtime_error("Expected a method that returns the signed integer literal");
    }
    expectResult(heap, method, literals[0], "The bare integer expression must return literal 0");
}

void compilesSmallIntegerAddition() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, "1 + 2");
    const auto literals = heap.literals(method);

    if (!std::ranges::equal(heap.bytecodes(method), sendOneAndReturn)) {
        throw std::runtime_error("Expected bytecode for a binary send to the integer literal");
    }
    if (literals.size() != 3 || heap.smallIntegerValue(literals[0]) != 1 ||
        heap.smallIntegerValue(literals[1]) != 2 || literals[2] != objects.additionSelector) {
        throw std::runtime_error("Expected 1, 2 and the bootstrap addition selector as literals");
    }

    const auto result = st80::executeMethod(heap, method);
    if (heap.classOf(result) != objects.smallIntegerClass || heap.smallIntegerValue(result) != 3) {
        throw std::runtime_error("Compiled 1 + 2 must return a SmallInteger with the value 3");
    }

    const auto signedMethod = st80::compileBootstrapExpression(heap, objects, "1+-2");
    if (heap.smallIntegerValue(st80::executeMethod(heap, signedMethod)) != -1) {
        throw std::runtime_error("An adjacent negative operand must keep its sign");
    }
}

void rejectsInvalidBootstrapExpressions() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array invalidExpressions{
        std::pair{"yourself", "Expected a decimal SmallInteger literal"},
        std::pair{"42x", "Expected a decimal SmallInteger literal"},
        std::pair{"9223372036854775808", "SmallInteger literal out of range"},
        std::pair{"42 yourself yourself", "Expected yourself or + after the SmallInteger literal"},
        std::pair{"1 +", "Expected a decimal SmallInteger literal"},
        std::pair{"1 + 2.5", "Expected a decimal SmallInteger literal"},
    };

    for (const auto& [source, expectedError] : invalidExpressions) {
        try {
            static_cast<void>(st80::compileBootstrapExpression(heap, objects, source));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == expectedError) {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected compilation to fail for " + std::string{source});
    }
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"compilesSmallIntegerYourself", compilesSmallIntegerYourself},
        TestCase{"compilesBootstrapIntegerLiteral", compilesBootstrapIntegerLiteral},
        TestCase{"compilesSmallIntegerAddition", compilesSmallIntegerAddition},
        TestCase{"rejectsInvalidBootstrapExpressions", rejectsInvalidBootstrapExpressions},
    };
    return st80::test::runTests(argc, argv, cases);
}
