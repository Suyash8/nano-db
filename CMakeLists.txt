cmake_minimum_required(VERSION 3.15)
project(nano-db VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
        Debug Release RelWithDebInfo MinSizeRel)
endif()

find_package(Threads REQUIRED)

function(nanodb_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endfunction()

include(FetchContent)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        52eb8108c5bdec04579160ae17225d66034bd723
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

include(GoogleTest)
enable_testing()

add_executable(nanodb_tests
    tests/test_main.cpp
    tests/test_simple_ts.cpp
    tests/test_bit_writer.cpp
    tests/test_bit_reader.cpp
    tests/test_timestamp_compression.cpp
    tests/test_timestamp_decompression.cpp
    tests/test_value_compression.cpp
    tests/test_codec_roundtrip.cpp
    tests/test_time_series_block.cpp
    tests/test_nanodb.cpp
    tests/test_concurrency.cpp
    tests/test_tcp_server.cpp
)
target_include_directories(nanodb_tests PRIVATE include)
target_link_libraries(nanodb_tests PRIVATE gtest_main Threads::Threads)
nanodb_enable_warnings(nanodb_tests)
gtest_discover_tests(nanodb_tests)

add_executable(nanodb_benchmark benchmarks/main.cpp)
target_include_directories(nanodb_benchmark PRIVATE include)
target_link_libraries(nanodb_benchmark PRIVATE Threads::Threads)
nanodb_enable_warnings(nanodb_benchmark)

add_executable(nanodb_shell src/shell.cpp)
target_include_directories(nanodb_shell PRIVATE include)
target_link_libraries(nanodb_shell PRIVATE Threads::Threads)
nanodb_enable_warnings(nanodb_shell)

add_executable(nanodb_server src/server.cpp)
target_include_directories(nanodb_server PRIVATE include)
target_link_libraries(nanodb_server PRIVATE Threads::Threads)
nanodb_enable_warnings(nanodb_server)
if(WIN32)
    target_link_libraries(nanodb_server PRIVATE ws2_32)
endif()
