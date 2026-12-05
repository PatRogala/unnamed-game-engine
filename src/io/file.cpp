#include "real/io/file.hpp"

#include <algorithm>
#include <memory>
#include <system_error>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

// Reads through Win32 rather than std::ifstream, because a stream reports only that opening
// failed, not why; GetLastError() says whether the file was missing or access was denied.

namespace real::io {
namespace {

struct HandleCloser {
    void operator()(HANDLE handle) const noexcept {
        CloseHandle(handle);
    }
};

using FileHandle = std::unique_ptr<void, HandleCloser>;

std::unexpected<Error> lastError() {
    return std::unexpected(
        detail::fromErrorCode({static_cast<int>(GetLastError()), std::system_category()}));
}

} // namespace

std::expected<std::vector<std::byte>, Error> readFile(const std::filesystem::path& path) {
    // Opening a directory fails with ERROR_ACCESS_DENIED, so non-files are told apart first.
    std::error_code statusError;
    const std::filesystem::file_status status = std::filesystem::status(path, statusError);
    if (status.type() == std::filesystem::file_type::not_found) {
        return std::unexpected(Error::NotFound);
    }
    if (statusError) {
        return std::unexpected(detail::fromErrorCode(statusError));
    }
    if (!std::filesystem::is_regular_file(status)) {
        return std::unexpected(Error::NotAFile);
    }

    HANDLE const rawHandle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (rawHandle == INVALID_HANDLE_VALUE) {
        return lastError();
    }
    const FileHandle file(rawHandle);

    LARGE_INTEGER size{};
    if (GetFileSizeEx(file.get(), &size) == FALSE) {
        return lastError();
    }

    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access): LARGE_INTEGER is a Win32 union.
    std::vector<std::byte> bytes(static_cast<std::size_t>(size.QuadPart));
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        // ReadFile takes a 32-bit count, so larger files are read in pieces.
        const auto request =
            static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, MAXDWORD));
        DWORD bytesRead = 0;
        if (ReadFile(file.get(), bytes.data() + offset, request, &bytesRead, nullptr) == FALSE) {
            return lastError();
        }
        if (bytesRead == 0) {
            // The file was truncated after its size was read.
            return std::unexpected(Error::ReadFailed);
        }
        offset += bytesRead;
    }
    return bytes;
}

} // namespace real::io
