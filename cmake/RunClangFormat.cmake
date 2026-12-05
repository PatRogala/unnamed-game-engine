# Script mode (cmake -P) helper for the format and format-check targets.
# Inputs: GIT_EXECUTABLE, CLANG_FORMAT_EXE, MODE (fix or check).
# Runs in the source directory, on every C++ file tracked by git.

execute_process(
    COMMAND "${GIT_EXECUTABLE}" ls-files --cached --others --exclude-standard -- *.hpp *.cpp
    OUTPUT_VARIABLE tracked_files
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)

if(tracked_files STREQUAL "")
    return()
endif()
string(REPLACE "\n" ";" files "${tracked_files}")

if(MODE STREQUAL "fix")
    set(mode_args -i)
elseif(MODE STREQUAL "check")
    set(mode_args --dry-run --Werror)
else()
    message(FATAL_ERROR "MODE must be 'fix' or 'check', got '${MODE}'")
endif()

execute_process(
    COMMAND "${CLANG_FORMAT_EXE}" ${mode_args} ${files}
    RESULT_VARIABLE exit_code)

if(NOT exit_code EQUAL 0)
    if(MODE STREQUAL "check")
        message(FATAL_ERROR
            "clang-format reported formatting differences; build the 'format' target to fix them")
    endif()
    message(FATAL_ERROR "clang-format failed with exit code ${exit_code}")
endif()
