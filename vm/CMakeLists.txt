cmake_minimum_required(VERSION 3.20)
project(st80_cpp LANGUAGES CXX)

add_executable(st80 src/main.cpp)
set_target_properties(st80 PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO
)
