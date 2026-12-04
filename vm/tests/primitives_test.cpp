#include "bootstrap.hpp"
#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "interpreter_test_support.hpp"
#include "primitives.hpp"
#include "test_runner.hpp"

#include <array>
#include <cstdint>
#include <limits>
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

void declinesSmallIntegerAdditionForInvalidOperands() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    const auto integer = heap.newSmallInteger(klass, 1);
    // Sharing the class isolates the heap format check from method dispatch.
    const auto ordinaryObject = heap.newInstance(klass, 0);
    constexpr auto addition = st80::Primitive::smallIntegerAdd;

    if (st80::tryPrimitive(heap, &heap, addition, integer, {}) ||
        st80::tryPrimitive(heap, &heap, addition, integer, std::array{integer, integer})) {
        throw std::runtime_error("SmallInteger addition must decline an incorrect argument count");
    }
    if (st80::tryPrimitive(heap, &heap, addition, ordinaryObject, std::array{integer})) {
        throw std::runtime_error("SmallInteger addition must decline a non-integer receiver");
    }
    if (st80::tryPrimitive(heap, &heap, addition, integer, std::array{ordinaryObject})) {
        throw std::runtime_error("SmallInteger addition must decline a non-integer argument");
    }
}

void rejectsSmallIntegerAdditionOnReadOnlyHeap() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto method = st80::compileBootstrapExpression(heap, objects, "1 + 2");

    try {
        static_cast<void>(st80::executeMethod(std::as_const(heap), method));
    } catch (const std::runtime_error& error) {
        if (std::string_view{error.what()} == "SmallInteger addition requires a mutable heap") {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected SmallInteger addition to require a mutable heap");
}

void acceptsSmallIntegerAdditionAtBothBounds() {
    Heap heap;
    const auto klass = heap.newInstance({}, 0);
    constexpr std::array bounds{
        std::numeric_limits<std::int64_t>::min(),
        std::numeric_limits<std::int64_t>::max(),
    };

    for (const auto bound : bounds) {
        const auto step = bound < 0 ? -1 : 1;
        const auto receiver = heap.newSmallInteger(klass, bound - step);
        const auto argument = heap.newSmallInteger(klass, step);
        const auto result = st80::tryPrimitive(
            heap, &heap, st80::Primitive::smallIntegerAdd, receiver, std::array{argument});
        if (!result || heap.classOf(*result) != klass || heap.smallIntegerValue(*result) != bound) {
            throw std::runtime_error("SmallInteger addition must accept the boundary result " +
                                     std::to_string(bound));
        }
    }
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"returnsClassFromPrimitive", returnsClassFromPrimitive},
        TestCase{"rejectsSmallIntegerAdditionOverflow", rejectsSmallIntegerAdditionOverflow},
        TestCase{"declinesSmallIntegerAdditionForInvalidOperands",
                 declinesSmallIntegerAdditionForInvalidOperands},
        TestCase{"rejectsSmallIntegerAdditionOnReadOnlyHeap", rejectsSmallIntegerAdditionOnReadOnlyHeap},
        TestCase{"acceptsSmallIntegerAdditionAtBothBounds", acceptsSmallIntegerAdditionAtBothBounds},
    };
    return st80::test::runTests(argc, argv, cases);
}
