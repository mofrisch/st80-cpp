cmake_minimum_required(VERSION 3.20)
project(st80_cpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)

# Build the VM once so the executable and tests link against the same implementation.
add_library(st80_vm src/heap.cpp src/interpreter.cpp)
target_include_directories(st80_vm PUBLIC src)

add_executable(st80 src/main.cpp)
target_link_libraries(st80 PRIVATE st80_vm)

# CTest provides BUILD_TESTING so the test executables can be omitted from a build.
include(CTest)
if(BUILD_TESTING)
    add_executable(st80_heap_test tests/heap_test.cpp)
    target_link_libraries(st80_heap_test PRIVATE st80_vm)
    add_test(NAME heap COMMAND st80_heap_test)

    add_executable(st80_interpreter_test tests/interpreter_test.cpp)
    target_link_libraries(st80_interpreter_test PRIVATE st80_vm)
    add_test(NAME interpreter COMMAND st80_interpreter_test)
endif()
