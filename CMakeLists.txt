cmake_minimum_required(VERSION 3.28)

project(real_engine
    VERSION 0.1.0
    DESCRIPTION "A custom 3D game engine"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(REAL_BUILD_TESTS "Build the engine's unit tests" ${PROJECT_IS_TOP_LEVEL})
option(REAL_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CompilerSetup)
include(CompilerWarnings)

add_subdirectory(src)

if(REAL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
