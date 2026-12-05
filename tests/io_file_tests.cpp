#include "real/io/error.hpp"
#include "real/io/file.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <random>
#include <span>
#include <string>
#include <system_error>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

namespace {

// A fresh directory under the system temporary directory, removed with its contents when the
// object is destroyed.
class TemporaryDirectory {
  public:
    TemporaryDirectory()
        : m_path(std::filesystem::temp_directory_path() /
                 ("real_io_tests_" + std::to_string(std::random_device{}()))) {
        std::filesystem::create_directories(m_path);
    }

    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    TemporaryDirectory(TemporaryDirectory&&) = delete;
    TemporaryDirectory& operator=(TemporaryDirectory&&) = delete;

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(m_path, ignored);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return m_path;
    }

  private:
    std::filesystem::path m_path;
};

void writeFile(const std::filesystem::path& path, std::span<const std::byte> bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
}

std::error_code systemError(DWORD code) {
    return {static_cast<int>(code), std::system_category()};
}

} // namespace

TEST_CASE("readFile returns a file's exact bytes", "[io]") {
    const TemporaryDirectory directory;
    const std::filesystem::path path = directory.path() / "data.bin";
    // Includes a zero byte and a "\r\n" pair, which text-mode reading would alter.
    constexpr std::array kBytes{std::byte{0x00}, std::byte{0x0D}, std::byte{0x0A}, std::byte{0x7F},
                                std::byte{0xFF}};
    writeFile(path, kBytes);

    const auto result = real::io::readFile(path);

    REQUIRE(result.has_value());
    CHECK(std::ranges::equal(*result, kBytes));
}

TEST_CASE("readFile returns no bytes for an empty file", "[io]") {
    const TemporaryDirectory directory;
    const std::filesystem::path path = directory.path() / "empty.bin";
    writeFile(path, {});

    const auto result = real::io::readFile(path);

    REQUIRE(result.has_value());
    CHECK(result->empty());
}

TEST_CASE("readFile reports a missing file as NotFound", "[io]") {
    const TemporaryDirectory directory;

    CHECK(real::io::readFile(directory.path() / "missing.bin").error() ==
          real::io::Error::NotFound);
    CHECK(real::io::readFile(directory.path() / "missing" / "file.bin").error() ==
          real::io::Error::NotFound);
}

TEST_CASE("readFile reports a directory as NotAFile", "[io]") {
    const TemporaryDirectory directory;

    CHECK(real::io::readFile(directory.path()).error() == real::io::Error::NotAFile);
}

TEST_CASE("system failures map to the io error that describes them", "[io]") {
    using real::io::Error;
    using real::io::detail::fromErrorCode;

    CHECK(fromErrorCode(systemError(ERROR_FILE_NOT_FOUND)) == Error::NotFound);
    CHECK(fromErrorCode(systemError(ERROR_PATH_NOT_FOUND)) == Error::NotFound);
    CHECK(fromErrorCode(systemError(ERROR_ACCESS_DENIED)) == Error::AccessDenied);
    CHECK(fromErrorCode(systemError(ERROR_SHARING_VIOLATION)) == Error::AccessDenied);
    CHECK(fromErrorCode(systemError(ERROR_CRC)) == Error::ReadFailed);
    CHECK(fromErrorCode(std::make_error_code(std::errc::no_such_file_or_directory)) ==
          Error::NotFound);
    CHECK(fromErrorCode(std::make_error_code(std::errc::permission_denied)) == Error::AccessDenied);
    CHECK(fromErrorCode(std::make_error_code(std::errc::io_error)) == Error::ReadFailed);
}

TEST_CASE("every io error has a description", "[io]") {
    using real::io::Error;

    CHECK(real::io::toString(Error::NotFound) == "not found");
    CHECK(real::io::toString(Error::AccessDenied) == "access denied");
    CHECK(real::io::toString(Error::NotAFile) == "not a file");
    CHECK(real::io::toString(Error::ReadFailed) == "read failed");
}
