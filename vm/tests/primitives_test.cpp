#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "interpreter_test_support.hpp"
#include "primitives.hpp"
#include "test_runner.hpp"

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using st80::Heap;
using st80::test::expectResult;
using st80::test::returnLiteral;
using st80::test::sendUnaryAndReturn;

void returnsClassFromPrimitive() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto receiver = heap.newInstance(klass, 0);
    const auto selector = heap.newInstance({}, 0);
    const auto fallbackResult = heap.newInstance({}, 0);

    // Give the fallback a distinct return value so the test can tell which path ran.
    const auto method = heap.newCompiledMethod(
        {}, std::array{fallbackResult}, returnLiteral, std::to_underlying(st80::Primitive::objectClass));
    heap.installMethod(klass, selector, method);
    const auto caller = heap.newCompiledMethod({}, std::array{receiver, selector}, sendUnaryAndReturn);

    expectResult(heap, caller, klass, "The class primitive must return the receiver's class");
}

void rejectsSmallIntegerAdditionOverflow() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    constexpr std::array expressions{
        "9223372036854775807 + 1",
        "-9223372036854775808 + -1",
    };

    for (const auto* source : expressions) {
        const auto method = st80::compileBootstrapExpression(heap, objects, source);
        try {
            static_cast<void>(st80::executeMethod(heap, method));
        } catch (const std::runtime_error& error) {
            if (std::string_view{error.what()} == "SmallInteger addition overflow") {
                continue;
            }
            throw;
        }
        throw std::runtime_error("Expected addition overflow for " + std::string{source});
    }
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"returnsClassFromPrimitive", returnsClassFromPrimitive},
        TestCase{"rejectsSmallIntegerAdditionOverflow", rejectsSmallIntegerAdditionOverflow},
    };
    return st80::test::runTests(argc, argv, cases);
}
