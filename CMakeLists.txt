cmake_minimum_required(VERSION 3.20)
project(redis_server LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-Wall -Wextra -Wpedantic)

add_library(kv_core INTERFACE)
target_include_directories(kv_core INTERFACE src)

add_executable(redis_server src/main.cpp)
target_link_libraries(redis_server PRIVATE kv_core)

include(FetchContent)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip)
FetchContent_MakeAvailable(googletest)

enable_testing()
add_executable(unit_tests tests/sanity_test.cpp)
target_link_libraries(unit_tests PRIVATE kv_core GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(unit_tests)