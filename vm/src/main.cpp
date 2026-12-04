#include "bootstrap_compiler.hpp"
#include "interpreter.hpp"
#include "primitives.hpp"
#include "workspace.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

std::string readBootstrapSource(const std::filesystem::path& path) {
    std::ifstream source{path, std::ios::binary};
    if (!source) {
        throw std::runtime_error("Cannot open Smalltalk source " + path.string());
    }
    return {std::istreambuf_iterator<char>{source}, std::istreambuf_iterator<char>{}};
}

} // namespace

int main(int argc, char* argv[]) try {
    const bool workspace = argc == 2 && std::string_view{argv[1]} == "--workspace";
    if (argc != 1 && !workspace) {
        throw std::invalid_argument("Usage: st80 [--workspace]");
    }

    st80::Heap heap;
    const auto objects = st80::bootstrap(heap);
    const std::filesystem::path sources{ST80_BOOTSTRAP_SOURCE_DIR};
    const auto loadMethod = [&](const char* filename) {
        return st80::loadQualifiedBootstrapMethod(heap, objects, readBootstrapSource(sources / filename));
    };

    static_cast<void>(loadMethod("invalidExpressionPrintString.st"));
    heap.setCollectionThreshold(1024 * 1024);
    std::cout.exceptions(std::ios::badbit | std::ios::failbit);
    if (workspace) {
        st80::runWorkspace(heap, objects, std::cin, std::cout);
        return EXIT_SUCCESS;
    }

    static_cast<void>(loadMethod("readLineFrom.st"));
    static_cast<void>(loadMethod("printResultOf.st"));
    const auto runFrom = loadMethod("runFrom.st");

    // The entry method sends runFrom: to standardOutput with standardInput as its argument.
    constexpr std::array startRepl{
        static_cast<std::byte>(st80::Opcode::pushLiteral), std::byte{0x21},
        std::byte{0xE2}, static_cast<std::byte>(st80::Opcode::returnTop),
    };
    const auto entry = heap.newCompiledMethod(
        {}, std::array{objects.standardOutput, objects.standardInput, runFrom}, startRepl);
    const st80::TerminalInput input{std::cin, objects.smallIntegerClass, objects.nilObject};
    static_cast<void>(st80::executeMethod(heap, entry, input, std::cout));
    std::cout.flush();
    return EXIT_SUCCESS;
} catch (const std::exception& error) {
    std::cerr << "st80: " << error.what() << '\n';
    return EXIT_FAILURE;
}
