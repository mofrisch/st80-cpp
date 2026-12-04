#include "bootstrap.hpp"
#include "interpreter_test_support.hpp"
#include "test_runner.hpp"

#include <array>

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

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"bootstrapsSmallIntegerYourself", bootstrapsSmallIntegerYourself},
    };
    return st80::test::runTests(argc, argv, cases);
}
