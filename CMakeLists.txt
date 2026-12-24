cmake_minimum_required(VERSION 3.14)

project(kvcache_project VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Default to RelWithDebInfo if no build type is specified
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# Global compiler warnings
add_compile_options(-Wall -Wextra -Wpedantic)

# Debug flags (with ASan/UBSan)
set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g -fsanitize=address,undefined -fno-omit-frame-pointer")
set(CMAKE_EXE_LINKER_FLAGS_DEBUG "-fsanitize=address,undefined")

# Release with Debug Info (for perf profiling!)
set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -g -fno-omit-frame-pointer")

# Pure Release
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")


include_directories(${PROJECT_SOURCE_DIR}/include)


# --------------------------------------------------
# Core Libraries
# --------------------------------------------------
add_library(resp_parser STATIC src/resp_parser.cpp)

add_library(store STATIC src/store.cpp)

add_library(query_executer STATIC src/query_executer.cpp)
target_link_libraries(query_executer PRIVATE store)

add_library(kvcache_server STATIC src/server.cpp)
target_link_libraries(kvcache_server PRIVATE resp_parser query_executer)


# --------------------------------------------------
# Main Executable
# --------------------------------------------------
add_executable(kvcache src/main.cpp )
target_link_libraries(kvcache PRIVATE kvcache_server)


# --------------------------------------------------
# Google Tests Import
# --------------------------------------------------

include(FetchContent)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY  https://github.com/google/googletest
    GIT_TAG        v1.15.2
)
FetchContent_MakeAvailable(googletest)
enable_testing()


include(GoogleTest)

# --------------------------------------------------
# KVcache Tests
# --------------------------------------------------

add_executable(kvcache_test tests/test_main.cpp)
target_link_libraries(kvcache_test PRIVATE gtest_main)
gtest_discover_tests(kvcache_test)

# --------------------------------------------------
# Smoke Tests
# --------------------------------------------------

add_executable(smoke_test tests/smoke_test.cpp)
target_link_libraries(smoke_test PRIVATE gtest_main)
gtest_discover_tests(smoke_test)


# --------------------------------------------------
# Store Tests
# --------------------------------------------------

add_executable(store_tests tests/store_tests.cpp)
target_link_libraries(store_tests PRIVATE gtest_main store)
gtest_discover_tests(store_tests)

# --------------------------------------------------
# Parser Tests
# --------------------------------------------------

add_executable(resp_parser_tests tests/resp_parser_tests.cpp)
target_link_libraries(resp_parser_tests PRIVATE gtest_main resp_parser)
gtest_discover_tests(resp_parser_tests)

# --------------------------------------------------
# Query Executer Tests
# --------------------------------------------------

add_executable(query_executer_tests tests/query_executer_tests.cpp)
target_link_libraries(query_executer_tests PRIVATE gtest_main query_executer)
gtest_discover_tests(query_executer_tests)

# --------------------------------------------------
# Server Tests
# --------------------------------------------------

add_executable(server_tests tests/server_tests.cpp)
target_link_libraries(server_tests PRIVATE gtest_main kvcache_server)
gtest_discover_tests(server_tests)

# --------------------------------------------------
# Flat Hash Map Tests
# --------------------------------------------------

add_executable(flat_hash_map_tests tests/flat_hash_map_tests.cpp)
target_link_libraries(flat_hash_map_tests PRIVATE gtest_main)
gtest_discover_tests(flat_hash_map_tests)

# --------------------------------------------------
# Tests Discovery
# --------------------------------------------------

# add_test(
#     NAME SmokeTest
#     COMMAND smoke_test
# # )


# --------------------------------------------------
# For Production — maximum optimization without debug overhead:bash
# --------------------------------------------------

# cmake -B build-release -DCMAKE_BUILD_TYPE=Release
# cmake --build build-release -j


# --------------------------------------------------
# For Profiling (perf) — compiles all libraries 
# with -O3 and debug symbols, without ASan:
# --------------------------------------------------

# cmake -B build-profile -DCMAKE_BUILD_TYPE=RelWithDebInfo
# cmake --build build-profile -j
# perf record -g ./build-profile/kvcache



# --------------------------------------------------
# For Testing & Debugging (ctest) — compiles all libraries and 
# tests with -O0, ASan, and UBSan:bash
# --------------------------------------------------

# cmake --build build-debug -j
# ctest --test-dir build-debug --output-on-failure