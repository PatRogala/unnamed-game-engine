#include "real/io/error.hpp"

#include "real/assert.hpp"

namespace real::io {

std::string_view toString(Error error) noexcept {
    switch (error) {
    case Error::NotFound:
        return "not found";
    case Error::AccessDenied:
        return "access denied";
    case Error::NotAFile:
        return "not a file";
    case Error::ReadFailed:
        return "read failed";
    case Error::WriteFailed:
        return "write failed";
    }
    REAL_UNREACHABLE();
}

namespace detail {

// Comparing with std::errc goes through the code's category, which maps Win32 codes such as
// ERROR_PATH_NOT_FOUND to their portable equivalent.
Error fromErrorCode(std::error_code code, Error otherwise) noexcept {
    if (code == std::errc::no_such_file_or_directory) {
        return Error::NotFound;
    }
    if (code == std::errc::permission_denied) {
        return Error::AccessDenied;
    }
    return otherwise;
}

} // namespace detail

} // namespace real::io
