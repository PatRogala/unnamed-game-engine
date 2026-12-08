#include "real/io/file.hpp"

#include <algorithm>
#include <memory>
#include <random>
#include <string>
#include <system_error>
#include <utility>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

// Reads and writes through Win32 rather than std::fstream, because a stream reports only that
// opening failed, not why; GetLastError() says whether the file was missing or access was denied.

namespace real::io {
namespace {

struct HandleCloser {
    void operator()(HANDLE handle) const noexcept {
        CloseHandle(handle);
    }
};

using FileHandle = std::unique_ptr<void, HandleCloser>;

std::unexpected<Error> lastError(Error otherwise) {
    return std::unexpected(detail::fromErrorCode(
        {static_cast<int>(GetLastError()), std::system_category()}, otherwise));
}

struct TemporaryFile {
    std::filesystem::path path;
    FileHandle handle;
};

// Creates an empty file beside `target`, named after it with a random suffix. Renaming within one
// folder never moves the bytes, which is what makes the final rename atomic. CREATE_NEW never
// opens a file that already exists, so a name another writer chose is tried again with a new one.
std::expected<TemporaryFile, Error> createTemporaryFileBeside(const std::filesystem::path& target) {
    constexpr int kAttempts = 8;
    std::random_device random;
    for (int attempt = 0; attempt < kAttempts; ++attempt) {
        std::filesystem::path path = target;
        path += L"." + std::to_wstring(random()) + L".tmp";
        HANDLE const rawHandle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                             FILE_ATTRIBUTE_NORMAL, nullptr);
        if (rawHandle != INVALID_HANDLE_VALUE) {
            return TemporaryFile{.path = std::move(path), .handle = FileHandle(rawHandle)};
        }
        if (GetLastError() != ERROR_FILE_EXISTS) {
            return lastError(Error::WriteFailed);
        }
    }
    return std::unexpected(Error::WriteFailed);
}

// Writes all of `bytes`, then waits until the operating system has them on disk, so the rename
// that follows never publishes a file whose contents are still only in memory.
std::expected<void, Error> writeAndFlush(HANDLE file, std::span<const std::byte> bytes) {
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        // WriteFile takes a 32-bit count, so larger buffers are written in pieces.
        const auto request =
            static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, MAXDWORD));
        DWORD bytesWritten = 0;
        if (WriteFile(file, bytes.data() + offset, request, &bytesWritten, nullptr) == FALSE) {
            return lastError(Error::WriteFailed);
        }
        if (bytesWritten == 0) {
            return std::unexpected(Error::WriteFailed);
        }
        offset += bytesWritten;
    }
    if (FlushFileBuffers(file) == FALSE) {
        return lastError(Error::WriteFailed);
    }
    return {};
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
        return std::unexpected(detail::fromErrorCode(statusError, Error::ReadFailed));
    }
    if (!std::filesystem::is_regular_file(status)) {
        return std::unexpected(Error::NotAFile);
    }

    HANDLE const rawHandle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (rawHandle == INVALID_HANDLE_VALUE) {
        return lastError(Error::ReadFailed);
    }
    const FileHandle file(rawHandle);

    LARGE_INTEGER size{};
    if (GetFileSizeEx(file.get(), &size) == FALSE) {
        return lastError(Error::ReadFailed);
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
            return lastError(Error::ReadFailed);
        }
        if (bytesRead == 0) {
            // The file was truncated after its size was read.
            return std::unexpected(Error::ReadFailed);
        }
        offset += bytesRead;
    }
    return bytes;
}

std::expected<void, Error> writeFileAtomically(const std::filesystem::path& path,
                                               std::span<const std::byte> bytes) {
    // Renaming over a directory fails with ERROR_ACCESS_DENIED, so non-files are told apart first.
    // A missing target is not an error: it is created.
    std::error_code statusError;
    const std::filesystem::file_status status = std::filesystem::status(path, statusError);
    if (status.type() != std::filesystem::file_type::not_found) {
        if (statusError) {
            return std::unexpected(detail::fromErrorCode(statusError, Error::WriteFailed));
        }
        if (!std::filesystem::is_regular_file(status)) {
            return std::unexpected(Error::NotAFile);
        }
    }

    std::expected<TemporaryFile, Error> temporary = createTemporaryFileBeside(path);
    if (!temporary) {
        return std::unexpected(temporary.error());
    }

    std::expected<void, Error> result = writeAndFlush(temporary->handle.get(), bytes);
    // The rename needs the file closed, and a failed write needs it closed to delete it.
    temporary->handle.reset();
    if (result && MoveFileExW(temporary->path.c_str(), path.c_str(),
                              MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE) {
        result = lastError(Error::WriteFailed);
    }
    if (!result) {
        DeleteFileW(temporary->path.c_str());
    }
    return result;
}

} // namespace real::io
