cmake_minimum_required(VERSION 3.20)
project(st80_cpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)

# Embed the hierarchy and methods so bootstrap can load them without reading files at runtime.
set(kernel_hierarchy_path "${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/kernel/ClassHierarchy.st")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${kernel_hierarchy_path}")
file(READ "${kernel_hierarchy_path}" kernel_hierarchy)

function(collect_kernel_methods class)
    set(method_sources "")
    foreach(method IN LISTS ARGN)
        set(method_path "${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/kernel/${class}/${method}.st")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${method_path}")
        file(READ "${method_path}" method_source)
        string(APPEND method_sources "    R\"smalltalk(${method_source})smalltalk\",\n")
    endforeach()
    set(kernel_methods "${kernel_methods}${method_sources}" PARENT_SCOPE)
endfunction()

set(kernel_methods "")
collect_kernel_methods(Object yourself identical equal notEqual class isMemberOf isKindOf isNil notNil instVarAt)
collect_kernel_methods(Behavior superclass inheritsFrom)
collect_kernel_methods(ClassDescription name printString)
collect_kernel_methods(Magnitude greaterThan lessThanOrEqual greaterThanOrEqual)
collect_kernel_methods(SmallInteger
    add subtract multiply lessThan greaterThan
    equal modulo floorDivide quotient printDigitOn printOn printNegativeOn printString)
collect_kernel_methods(True printString not conjunction disjunction)
collect_kernel_methods(False printString not conjunction disjunction)
collect_kernel_methods(UndefinedObject printString isNil notNil)
collect_kernel_methods(String size at byteAt evaluate asString printString printOn)
collect_kernel_methods(Symbol asString printString)
collect_kernel_methods(Character asciiValue printString)
collect_kernel_methods(WriteStream writeString nextPutQuotedByte)
collect_kernel_methods(TerminalInput nextByte)
collect_kernel_methods(TerminalOutput nextPutByte)
collect_kernel_methods(ByteWriteBuffer new nextPutByte contents)
configure_file(cmake/KernelMethods.hpp.in generated/KernelMethods.hpp @ONLY)

# Build the VM once so the executable and tests link against the same implementation.
add_library(st80_vm
    src/bootstrap.cpp
    src/bootstrap_compiler.cpp
    src/heap.cpp
    src/interpreter.cpp
    src/primitives.cpp
)
target_include_directories(st80_vm PUBLIC src)
target_include_directories(st80_vm PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

add_executable(st80 src/main.cpp)
target_link_libraries(st80 PRIVATE st80_vm)
target_compile_definitions(st80 PRIVATE ST80_BOOTSTRAP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/compiler")

# CTest provides BUILD_TESTING so the test executables can be omitted from a build.
include(CTest)
if(BUILD_TESTING)
    set(vm_test_registrations
        "include([==[${CMAKE_CURRENT_SOURCE_DIR}/cmake/DiscoverVmTests.cmake]==])\n")
    foreach(suite IN ITEMS heap interpreter bootstrap bootstrap_compiler primitives)
        set(target st80_${suite}_test)
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/tests/${suite}_test.cpp")
        add_executable(${target} "${source}")
        target_link_libraries(${target} PRIVATE st80_vm)
        # Keep test sources visible to CMake Tools' configure-on-save hook.
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
        string(APPEND vm_test_registrations
            "discover_vm_tests(${suite} [==[${source}]==] [==[$<TARGET_FILE:${target}>]==])\n")
    endforeach()
    target_compile_definitions(st80_bootstrap_compiler_test PRIVATE
        ST80_SCANNER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/compiler/firstByteOf.st"
        ST80_SECOND_BYTE_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/compiler/secondByteFrom.st"
        ST80_READ_BYTE_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/compiler/readByteFrom.st"
        ST80_SKIP_XS_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/compiler/skipXsFrom.st"
        ST80_READ_LINE_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/compiler/readLineFrom.st"
        ST80_INVALID_EXPRESSION_PRINT_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/compiler/invalidExpressionPrintString.st"
        ST80_PRINT_RESULT_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/compiler/printResultOf.st"
        ST80_RUN_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../smalltalk/compiler/runFrom.st")

    # CTest needs a fixed include path. Multi-config builds have separate test executables.
    set(vm_test_include "${CMAKE_CURRENT_BINARY_DIR}/vm-tests.cmake")
    get_property(vm_test_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(vm_test_multi_config)
        list(GET CMAKE_CONFIGURATION_TYPES 0 vm_test_default_config)
        file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/vm-tests-$<CONFIG>.cmake"
            CONTENT "${vm_test_registrations}")
        file(CONFIGURE OUTPUT "${vm_test_include}" CONTENT [=[
if(CTEST_CONFIGURATION_TYPE)
    set(vm_test_config "${CTEST_CONFIGURATION_TYPE}")
else()
    set(vm_test_config "@vm_test_default_config@")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/vm-tests-${vm_test_config}.cmake")
]=] @ONLY)
    else()
        file(GENERATE OUTPUT "${vm_test_include}" CONTENT "${vm_test_registrations}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${vm_test_include}")
endif()
