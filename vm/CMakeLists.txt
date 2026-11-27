cmake_minimum_required(VERSION 3.20)
project(st80_cpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)

add_library(st80_heap src/heap.cpp)
target_include_directories(st80_heap PUBLIC src)

add_executable(st80 src/main.cpp)
target_link_libraries(st80 PRIVATE st80_heap)

include(CTest)
if(BUILD_TESTING)
    add_executable(st80_heap_test tests/heap_test.cpp)
    target_link_libraries(st80_heap_test PRIVATE st80_heap)
    add_test(NAME heap COMMAND st80_heap_test)
endif()
