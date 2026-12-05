# Project-wide compiler requirements and language-mode settings.
# Include right after project() so they apply to every target.

# MSVC is true for both cl and clang-cl (MSVC-style command line); the ID check
# rejects other MSVC-compatible compilers such as Intel's.
if(NOT MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(MSVC|Clang)$")
    message(FATAL_ERROR
        "Unsupported compiler '${CMAKE_CXX_COMPILER_ID}': only MSVC and clang-cl are supported")
endif()

# Minimum versions are the ones the project is actually built and tested with.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set(real_min_compiler_version 19.52)
else()
    set(real_min_compiler_version 22)
endif()

if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS real_min_compiler_version)
    message(FATAL_ERROR
        "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION} is too old: "
        "${real_min_compiler_version} or newer is required")
endif()

# CMake maps C++23 to /std:c++latest for MSVC, which also enables C++26 preview
# features. MSVC 19.52+ has a stable /std:c++23, so request exactly that.
# Remove this once CMake's MSVC-CXX module maps C++23 to /std:c++23 itself.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set(CMAKE_CXX23_STANDARD_COMPILE_OPTION "-std:c++23")
    set(CMAKE_CXX23_EXTENSION_COMPILE_OPTION "-std:c++23")
endif()

# The project uses headers, not C++20 modules; skip the per-source module scan.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# Conformance settings, so both compilers behave alike:
#   /Zc:__cplusplus  report the real standard version in __cplusplus
#   /utf-8           UTF-8 source and execution charsets, independent of locale
#   /Zc:preprocessor standard-conforming preprocessor; MSVC only, because
#                    clang-cl's preprocessor already conforms and rejects the flag
add_compile_options(/Zc:__cplusplus /utf-8)
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    add_compile_options(/Zc:preprocessor)
endif()
