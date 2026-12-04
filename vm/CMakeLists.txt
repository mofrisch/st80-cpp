cmake_minimum_required(VERSION 3.20)
project(st80_cpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)

# Build the VM once so the executable and tests link against the same implementation.
add_library(st80_vm
    src/bootstrap.cpp
    src/bootstrap_compiler.cpp
    src/heap.cpp
    src/interpreter.cpp
    src/primitives.cpp
)
target_include_directories(st80_vm PUBLIC src)

add_executable(st80 src/main.cpp)
target_link_libraries(st80 PRIVATE st80_vm)

# CTest provides BUILD_TESTING so the test executables can be omitted from a build.
include(CTest)
if(BUILD_TESTING)
    function(add_vm_test_suite suite)
        set(target st80_${suite}_test)
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/tests/${suite}_test.cpp")
        add_executable(${target} "${source}")
        target_link_libraries(${target} PRIVATE st80_vm)

        # CMake Tools uses DEF_SOURCE_LINE to put the Run action next to each case.
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
        file(READ "${source}" source_text)
        string(PREPEND source_text "\n")
        foreach(test_case IN LISTS ARGN)
            set(test_name ${suite}.${test_case})
            add_test(NAME ${test_name} COMMAND ${target} ${test_case})

            string(REGEX MATCH "\n[ \t]*void[ \t]+${test_case}[ \t]*\\(" declaration "${source_text}")
            if(declaration)
                string(FIND "${source_text}" "${declaration}" declaration_offset)
                string(SUBSTRING "${source_text}" 0 ${declaration_offset} preceding_source)
                string(REGEX MATCHALL "\n" preceding_lines "${preceding_source}")
                list(LENGTH preceding_lines preceding_line_count)
                math(EXPR line_number "${preceding_line_count} + 1")
                set_tests_properties(${test_name} PROPERTIES DEF_SOURCE_LINE "${source}:${line_number}")
            endif()
        endforeach()
    endfunction()

    add_vm_test_suite(heap
        setsBootstrapClass
        initializesInstanceFields
        storesSmallIntegerWithClass
        storesCompiledMethodPayload
        allowsEmptyMethodPayload
        keepsPayloadViewsValidAsHeapGrows
    )

    add_vm_test_suite(interpreter
        returnsTopLiteral
        rejectsInvalidEntryBytecode
        dispatchesOnCurrentReceiverClass
        rejectsInvalidSends
        yourselfReturnsEachReceiver
        valueReturnsEachReceiversFirstField
        rejectsInvalidFieldAccess
        passesArgumentToBytecode
        replacesSendOperandsWithResult
        fallsBackForUnknownPrimitive
        preservesArgumentForPrimitiveFallback
    )

    add_vm_test_suite(bootstrap
        bootstrapsSmallIntegerYourself
    )

    add_vm_test_suite(bootstrap_compiler
        compilesSmallIntegerYourself
        compilesBootstrapIntegerLiteral
        compilesSmallIntegerAddition
        rejectsInvalidBootstrapExpressions
    )

    add_vm_test_suite(primitives
        returnsClassFromPrimitive
        rejectsSmallIntegerAdditionOverflow
    )
endif()
