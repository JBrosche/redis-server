cmake_minimum_required(VERSION 3.20)
project(redis_server LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-Wall -Wextra -Wpedantic)

add_library(kv_core STATIC)
target_sources(kv_core PRIVATE src/resp_parser.cpp src/resp_writer.cpp 
                src/commands.cpp src/server.cpp src/keyspace.cpp)
target_include_directories(kv_core PUBLIC src)

add_executable(redis_server src/main.cpp)
target_link_libraries(redis_server PRIVATE kv_core)

include(FetchContent)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip)
FetchContent_MakeAvailable(googletest)

enable_testing()
add_executable(unit_tests tests/sanity_test.cpp tests/resp_parser_test.cpp 
                tests/resp_writer_test.cpp tests/commands_test.cpp tests/keyspace_test.cpp
                tests/keyspace_expiry_test.cpp tests/expiry_commands_test.cpp
                tests/set_expiry_test.cpp tests/keyspace_sweep_test.cpp
                tests/list_commands_test.cpp tests/hash_commands_test.cpp)
target_link_libraries(unit_tests PRIVATE kv_core GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(unit_tests)
