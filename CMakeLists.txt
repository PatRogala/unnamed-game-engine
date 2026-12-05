cmake_minimum_required(VERSION 3.28)

# The vcpkg toolchain installs manifest dependencies while project() runs, so the
# test-only feature has to be selected here, before REAL_BUILD_TESTS is declared.
if(NOT DEFINED REAL_BUILD_TESTS OR REAL_BUILD_TESTS)
    list(APPEND VCPKG_MANIFEST_FEATURES tests)
endif()

project(real_engine
    VERSION 0.1.0
    DESCRIPTION "A custom 3D game engine"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(REAL_BUILD_TESTS "Build the engine's unit tests" ${PROJECT_IS_TOP_LEVEL})
option(REAL_WARNINGS_AS_ERRORS "Treat compiler warnings in project targets as errors" ${PROJECT_IS_TOP_LEVEL})

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CompilerSetup)
include(CompilerWarnings)
include(CodeQuality)

add_subdirectory(src)

if(REAL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
