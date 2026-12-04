#include "bootstrap.hpp"
#include "interpreter_test_support.hpp"
#include "test_runner.hpp"

#include <array>
#include <stdexcept>
#include <utility>

namespace {

using st80::Heap;
using st80::test::expectResult;
using st80::test::sendUnaryAndReturn;

void bootstrapsSmallIntegerYourself() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto integer = heap.newSmallInteger(objects.smallIntegerClass, 42);
    const auto caller = heap.newCompiledMethod(
        {}, std::array{integer, objects.yourselfSelector}, sendUnaryAndReturn);

    expectResult(heap, caller, integer, "42 yourself must return the original Oop");
}

void bootstrapsSmallIntegerPrimitiveMethods() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const std::array methods{
        std::pair{objects.additionSelector, 1u},
        std::pair{objects.subtractionSelector, 2u},
        std::pair{objects.lessThanSelector, 3u},
        std::pair{objects.greaterThanSelector, 4u},
        std::pair{objects.lessThanOrEqualSelector, 5u},
        std::pair{objects.greaterThanOrEqualSelector, 6u},
        std::pair{objects.equalitySelector, 7u},
        std::pair{objects.notEqualSelector, 8u},
        std::pair{objects.multiplicationSelector, 9u},
        std::pair{objects.moduloSelector, 11u},
        std::pair{objects.floorDivideSelector, 12u},
        std::pair{objects.identitySelector, 110u},
    };
    for (const auto& [selector, primitive] : methods) {
        const auto method = heap.lookupMethod(objects.smallIntegerClass, selector);
        if (!method || heap.primitiveNumber(*method) != primitive) {
            throw std::runtime_error("SmallInteger must load its primitive binding from the kernel");
        }
    }
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"bootstrapsSmallIntegerYourself", bootstrapsSmallIntegerYourself},
        TestCase{"bootstrapsSmallIntegerPrimitiveMethods", bootstrapsSmallIntegerPrimitiveMethods},
    };
    return st80::test::runTests(argc, argv, cases);
}
