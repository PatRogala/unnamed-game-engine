# Formatting (clang-format) and static analysis (clang-tidy) for project sources.
#
# Formatting and diagnostics change between LLVM major versions, so only tools of
# one major version are accepted. It matches the minimum clang-cl version, so the
# tools bundled with a supported Visual Studio installation qualify.
#
# Pass -DCLANG_FORMAT_EXE=<path> or -DCLANG_TIDY_EXE=<path> to choose a specific
# executable instead of searching PATH and the Visual Studio LLVM directory.

set(real_llvm_tools_major 22)

# Visual Studio's "C++ Clang tools" component; the developer shell sets VCINSTALLDIR.
set(real_llvm_tool_hints "$ENV{VCINSTALLDIR}Tools/Llvm/x64/bin")

function(real_llvm_tool_major executable result_var)
    execute_process(
        COMMAND "${executable}" --version
        OUTPUT_VARIABLE version_output
        ERROR_QUIET
        RESULT_VARIABLE exit_code)
    if(exit_code EQUAL 0 AND version_output MATCHES "version ([0-9]+)\\.")
        set(${result_var} ${CMAKE_MATCH_1} PARENT_SCOPE)
    else()
        set(${result_var} "" PARENT_SCOPE)
    endif()
endfunction()

# find_program() validator: skips executables of any other major version, so an
# older LLVM earlier on PATH does not hide a suitable one later.
function(real_validate_llvm_tool result_var executable)
    real_llvm_tool_major("${executable}" major)
    if(NOT major STREQUAL real_llvm_tools_major)
        set(${result_var} FALSE PARENT_SCOPE)
    endif()
endfunction()

# Sets <cache_var> to a <tool_name> executable and <found_var> to whether it is
# usable. An explicitly passed path skips the search, so it is checked here too.
function(real_find_llvm_tool cache_var tool_name found_var)
    find_program(${cache_var} ${tool_name}
        HINTS ${real_llvm_tool_hints}
        VALIDATOR real_validate_llvm_tool
        DOC "${tool_name} ${real_llvm_tools_major}.x executable")

    set(${found_var} FALSE PARENT_SCOPE)
    if(NOT ${cache_var})
        set(reason "no ${tool_name} ${real_llvm_tools_major}.x found")
    else()
        real_llvm_tool_major("${${cache_var}}" major)
        if(major STREQUAL real_llvm_tools_major)
            set(${found_var} TRUE PARENT_SCOPE)
            return()
        endif()
        set(reason "${${cache_var}} is version '${major}', not ${real_llvm_tools_major}.x")
    endif()
    set(${found_var}_REASON "${reason}" PARENT_SCOPE)
endfunction()

if(PROJECT_IS_TOP_LEVEL)
    find_package(Git QUIET)
    real_find_llvm_tool(CLANG_FORMAT_EXE clang-format clang_format_found)

    if(NOT Git_FOUND)
        message(STATUS "Format targets disabled: git not found")
    elseif(NOT clang_format_found)
        message(STATUS "Format targets disabled: ${clang_format_found_REASON}")
    else()
        # The file list is collected when the target runs, so new files are covered
        # without reconfiguring.
        foreach(mode IN ITEMS fix check)
            if(mode STREQUAL "fix")
                set(target_name format)
                set(comment "Formatting sources with clang-format")
            else()
                set(target_name format-check)
                set(comment "Checking source formatting with clang-format")
            endif()
            add_custom_target(${target_name}
                COMMAND "${CMAKE_COMMAND}"
                    -D "GIT_EXECUTABLE=${GIT_EXECUTABLE}"
                    -D "CLANG_FORMAT_EXE=${CLANG_FORMAT_EXE}"
                    -D "MODE=${mode}"
                    -P "${PROJECT_SOURCE_DIR}/cmake/RunClangFormat.cmake"
                WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
                COMMENT "${comment}"
                VERBATIM)
        endforeach()
    endif()
endif()

option(REAL_ENABLE_CLANG_TIDY "Run clang-tidy on project sources while compiling" OFF)

if(REAL_ENABLE_CLANG_TIDY)
    real_find_llvm_tool(CLANG_TIDY_EXE clang-tidy clang_tidy_found)
    if(NOT clang_tidy_found)
        message(FATAL_ERROR "REAL_ENABLE_CLANG_TIDY is ON, but ${clang_tidy_found_REASON}")
    endif()
    # Initializes CXX_CLANG_TIDY on targets created after this point. Third-party
    # code from vcpkg is prebuilt, so only project targets are analyzed.
    set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_EXE}" --quiet)
endif()
