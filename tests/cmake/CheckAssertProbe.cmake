# Script mode (cmake -P) test driver for real_assert_probe.
# Inputs: PROBE (path to the executable), MODE (assert or unreachable).
#
# ctest can check either the exit code or the output of a test, not both, so this
# script runs the probe and checks both. The timeout turns a modal error dialog,
# which would block an unattended run, into a test failure.

execute_process(
    COMMAND "${PROBE}" "${MODE}"
    RESULT_VARIABLE exit_code
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
    TIMEOUT 30)

# std::abort() exits with code 3 on Windows.
if(NOT exit_code STREQUAL "3")
    message(FATAL_ERROR "Expected the probe to abort with exit code 3, got '${exit_code}'.\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}")
endif()

if(MODE STREQUAL "assert")
    set(expected_patterns
        "Assertion failed: value == 2"
        "Message: probe message"
        "assert_probe\\.cpp\\([0-9]+\\)"
        "failAssertion")
elseif(MODE STREQUAL "unreachable")
    set(expected_patterns
        "Unreachable code reached"
        "assert_probe\\.cpp\\([0-9]+\\)"
        "reachUnreachable")
else()
    message(FATAL_ERROR "MODE must be 'assert' or 'unreachable', got '${MODE}'")
endif()

foreach(pattern IN LISTS expected_patterns)
    if(NOT stderr MATCHES "${pattern}")
        message(FATAL_ERROR "The probe's stderr does not match '${pattern}'.\nstderr:\n${stderr}")
    endif()
endforeach()
