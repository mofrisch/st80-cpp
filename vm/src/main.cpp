#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "primitives.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {

std::string readBootstrapSource(const std::filesystem::path& path) {
    std::ifstream source{path, std::ios::binary};
    if (!source) {
        throw std::runtime_error("Cannot open Smalltalk source " + path.string());
    }
    return {std::istreambuf_iterator<char>{source}, std::istreambuf_iterator<char>{}};
}

} // namespace

int main() try {
    st80::Heap heap;
    const auto objects = st80::bootstrap(heap);
    const std::filesystem::path sources{ST80_BOOTSTRAP_SOURCE_DIR};
    const auto loadMethod = [&](st80::Oop klass, const char* filename) {
        return st80::loadBootstrapMethod(heap, objects, klass, readBootstrapSource(sources / filename));
    };

    const auto outputClass = heap.classOf(objects.standardOutput);
    static_cast<void>(loadMethod(objects.byteWriteBufferClass, "readLineFrom.st"));
    static_cast<void>(loadMethod(objects.smallIntegerClass, "printDigitOn.st"));
    static_cast<void>(loadMethod(objects.smallIntegerClass, "printOn.st"));
    static_cast<void>(loadMethod(objects.smallIntegerClass, "printString.st"));
    static_cast<void>(loadMethod(heap.classOf(objects.invalidExpression), "invalidExpressionPrintString.st"));
    static_cast<void>(loadMethod(outputClass, "writeString.st"));
    static_cast<void>(loadMethod(outputClass, "printResultOf.st"));
    const auto runFrom = loadMethod(outputClass, "runFrom.st");

    // The entry method sends runFrom: to standardOutput with standardInput as its argument.
    constexpr std::array startRepl{
        static_cast<std::byte>(st80::Opcode::pushLiteral), std::byte{0x21},
        std::byte{0xE2}, static_cast<std::byte>(st80::Opcode::returnTop),
    };
    const auto entry = heap.newCompiledMethod(
        {}, std::array{objects.standardOutput, objects.standardInput, runFrom}, startRepl);
    const st80::TerminalInput input{std::cin, objects.smallIntegerClass, objects.nilObject};
    std::cout.exceptions(std::ios::badbit | std::ios::failbit);
    static_cast<void>(st80::executeMethod(heap, entry, input, std::cout));
    std::cout.flush();
    return EXIT_SUCCESS;
} catch (const std::exception& error) {
    std::cerr << "st80: " << error.what() << '\n';
    return EXIT_FAILURE;
}
