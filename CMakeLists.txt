cmake_minimum_required(VERSION 3.15)
project(nano-db VERSION 2.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
        Debug Release RelWithDebInfo MinSizeRel)
endif()

option(NANODB_BUILD_TESTS "Build NanoDB unit and integration tests" ON)
option(NANODB_BUILD_BENCHMARKS "Build NanoDB benchmark executable" ON)
option(NANODB_BUILD_EXAMPLES "Build NanoDB library usage example" ON)

find_package(Threads REQUIRED)

function(nanodb_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endfunction()

# Header-only library target
add_library(nanodb INTERFACE)
add_library(nanodb::nanodb ALIAS nanodb)
target_compile_features(nanodb INTERFACE cxx_std_20)
target_include_directories(nanodb INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(nanodb INTERFACE Threads::Threads)

# CLI shell and TCP server binaries
add_executable(nanodb_shell src/shell.cpp)
target_link_libraries(nanodb_shell PRIVATE nanodb::nanodb)
nanodb_enable_warnings(nanodb_shell)

add_executable(nanodb_server src/server.cpp)
target_link_libraries(nanodb_server PRIVATE nanodb::nanodb)
nanodb_enable_warnings(nanodb_server)
if(WIN32)
    target_link_libraries(nanodb_server PRIVATE ws2_32)
endif()

if(NANODB_BUILD_BENCHMARKS)
    add_executable(nanodb_benchmark benchmarks/main.cpp)
    target_link_libraries(nanodb_benchmark PRIVATE nanodb::nanodb)
    nanodb_enable_warnings(nanodb_benchmark)
endif()

if(NANODB_BUILD_EXAMPLES)
    add_executable(nanodb_example examples/library_usage.cpp)
    target_link_libraries(nanodb_example PRIVATE nanodb::nanodb)
    nanodb_enable_warnings(nanodb_example)
endif()

if(NANODB_BUILD_TESTS)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        52eb8108c5bdec04579160ae17225d66034bd723
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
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
    target_link_libraries(nanodb_tests PRIVATE nanodb::nanodb gtest_main)
    nanodb_enable_warnings(nanodb_tests)
    gtest_discover_tests(nanodb_tests)
endif()

# Install rules and CMake package export
install(TARGETS nanodb nanodb_shell nanodb_server
    EXPORT nanodbTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(EXPORT nanodbTargets
    FILE nanodbTargets.cmake
    NAMESPACE nanodb::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/nanodb
)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/nanodbConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/nanodbConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/nanodb
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/nanodbConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/nanodbConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/nanodbConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/nanodb
)
