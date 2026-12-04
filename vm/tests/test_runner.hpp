#pragma once

#include <cstdlib>
#include <exception>
#include <iostream>
#include <span>
#include <string_view>

namespace st80::test {

struct TestCase {
    std::string_view name;
    void (*run)();
};

// CTest passes one case name. Running the executable directly runs the whole suite.
inline int runTests(int argc, char* argv[], std::span<const TestCase> cases) {
    if (argc > 2) {
        std::cerr << "Usage: " << argv[0] << " [test-case]\n";
        return EXIT_FAILURE;
    }

    const std::string_view selectedCase = argc == 2 ? argv[1] : "";
    bool ranCase = false;
    for (const auto& testCase : cases) {
        if (argc == 2 && testCase.name != selectedCase) {
            continue;
        }
        ranCase = true;
        try {
            testCase.run();
        } catch (const std::exception& error) {
            std::cerr << testCase.name << ": " << error.what() << '\n';
            return EXIT_FAILURE;
        }
    }

    if (!ranCase) {
        std::cerr << "Unknown test case: " << selectedCase << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

} // namespace st80::test
