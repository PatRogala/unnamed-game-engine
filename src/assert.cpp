#include "real/assert.hpp"

#include <cstdio>
#include <cstdlib>
#include <format>
#include <string>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

namespace real::detail {
namespace {

// In the Debug CRT, abort() opens a modal "Abort / Retry / Ignore" dialog, which blocks
// unattended runs. Turn it off, together with the Windows Error Reporting prompt, so the
// process always ends at once. Called before formatting the report, so the dialog also
// stays off if formatting throws and the noexcept boundary terminates the program.
void disableAbortDialog() noexcept {
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
}

[[noreturn]] void reportAndAbort(const std::string& report) noexcept {
    std::fputs(report.c_str(), stderr);
    std::fflush(stderr);
    OutputDebugStringA(report.c_str());
    std::abort();
}

std::string formatLocation(const std::source_location& location) {
    return std::format("  Location: {}({}) in {}\n", location.file_name(), location.line(),
                       location.function_name());
}

} // namespace

void assertionFailed(std::string_view condition, std::string_view message,
                     const std::source_location& location) noexcept {
    disableAbortDialog();
    std::string report = std::format("Assertion failed: {}\n", condition);
    if (!message.empty()) {
        report += std::format("  Message: {}\n", message);
    }
    report += formatLocation(location);
    reportAndAbort(report);
}

void unreachableReached(const std::source_location& location) noexcept {
    disableAbortDialog();
    reportAndAbort("Unreachable code reached\n" + formatLocation(location));
}

bool isDebuggerAttached() noexcept {
    return IsDebuggerPresent() != FALSE;
}

} // namespace real::detail
