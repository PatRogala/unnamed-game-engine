#ifndef REAL_PLATFORM_ERROR_HPP
#define REAL_PLATFORM_ERROR_HPP

#include <cstdint>
#include <string_view>

namespace real::platform {

// The recoverable failures the platform subsystem reports. The operating system's own
// description of a failure is logged under the Platform log category where it happens.
enum class Error : std::uint8_t {
    InitFailed,
    WindowCreationFailed,
    MouseCaptureFailed,
    ExecutableDirectoryUnknown,
};

// A short lowercase description, such as "init failed", for log messages.
[[nodiscard]] std::string_view toString(Error error) noexcept;

} // namespace real::platform

#endif // REAL_PLATFORM_ERROR_HPP
