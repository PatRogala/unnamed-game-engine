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
option(REAL_BUILD_EXAMPLES "Build the example applications" ${PROJECT_IS_TOP_LEVEL})
option(REAL_BUILD_APPS "Build the applications in apps/" ${PROJECT_IS_TOP_LEVEL})
option(REAL_WARNINGS_AS_ERRORS "Treat compiler warnings in project targets as errors" ${PROJECT_IS_TOP_LEVEL})

# Engine assertions follow their own switch rather than NDEBUG, so they can also be
# turned on in an optimized build. See docs/adr/0002-own-assertion-macro.md.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(real_enable_asserts_default ON)
else()
    set(real_enable_asserts_default OFF)
endif()
option(REAL_ENABLE_ASSERTS "Enable REAL_ASSERT checks" ${real_enable_asserts_default})

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CompilerSetup)
include(CompilerWarnings)
include(CodeQuality)
include(AgilitySdk)
include(Shaders)

add_subdirectory(src)

if(REAL_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# Before tests/, which adds a smoke test for each application that is built.
if(REAL_BUILD_APPS)
    add_subdirectory(apps)
endif()

if(REAL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
