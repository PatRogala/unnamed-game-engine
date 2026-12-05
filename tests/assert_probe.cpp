// Triggers one assertion failure, chosen by the first argument, so that
// CheckAssertProbe.cmake can verify how the process ends. A failure cannot be
// tested inside Catch2, because it aborts the process.

#include "real/assert.hpp"

#include <cstddef>
#include <span>
#include <string_view>

namespace {

void failAssertion() {
    const int value = 1;
    REAL_ASSERT(value == 2, "probe message");
}

void reachUnreachable() {
    REAL_UNREACHABLE();
}

} // namespace

int main(int argc, char* argv[]) {
    const auto args = std::span(argv, static_cast<std::size_t>(argc));
    const std::string_view mode = args.size() > 1 ? args.subspan(1).front() : "";

    if (mode == "assert") {
        failAssertion();
    } else if (mode == "unreachable") {
        reachUnreachable();
    }
    // Reaching this point means the probe did not end the process as expected.
    return 0;
}
