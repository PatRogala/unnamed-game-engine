#ifndef REAL_IO_ERROR_HPP
#define REAL_IO_ERROR_HPP

#include <cstdint>
#include <string_view>
#include <system_error>

namespace real::io {

// The recoverable failures the io subsystem reports. Callers in other subsystems translate it
// into their own error type rather than passing it on; see docs/conventions.md#errors.
enum class Error : std::uint8_t {
    NotFound,
    AccessDenied,
    NotAFile,
    ReadFailed,
    WriteFailed,
};

// A short lowercase description, such as "not found", for log messages.
[[nodiscard]] std::string_view toString(Error error) noexcept;

namespace detail {

// Maps an operating-system or standard-library failure to the io error that describes it.
// Anything without a more specific error becomes `otherwise`, such as ReadFailed for a read.
[[nodiscard]] Error fromErrorCode(std::error_code code, Error otherwise) noexcept;

} // namespace detail

} // namespace real::io

#endif // REAL_IO_ERROR_HPP
