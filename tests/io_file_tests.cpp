#include "real/io/error.hpp"
#include "real/io/file.hpp"
#include "real/io/utf8_path.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
// After Windows.h, which it needs.
#include <sddl.h>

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

// The names of the entries in `directory`, in the order listed, which shows a leftover temporary
// file as well as a missing one.
std::vector<std::filesystem::path> entriesIn(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> names;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(directory)) {
        names.push_back(entry.path().filename());
    }
    return names;
}

std::vector<std::byte> bytesOf(std::string_view text) {
    std::vector<std::byte> bytes(text.size());
    std::ranges::transform(text, bytes.begin(), [](char c) { return static_cast<std::byte>(c); });
    return bytes;
}

// Replaces the directory's access list with one given in SDDL, the text form of Windows security
// descriptors. The list is set on the directory alone; files already in it keep theirs.
void setAccessList(const std::filesystem::path& directory, const wchar_t* sddl) {
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    REQUIRE(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor,
                                                                 nullptr) != FALSE);
    const BOOL set = SetFileSecurityW(directory.c_str(), DACL_SECURITY_INFORMATION, descriptor);
    LocalFree(descriptor);
    REQUIRE(set != FALSE);
}

// While it lives, nobody may add files to the directory, though everything else is allowed. A
// directory's read-only attribute would not do: Windows ignores it for directories.
class FilesRefusedIn {
  public:
    explicit FilesRefusedIn(std::filesystem::path directory) : m_directory(std::move(directory)) {
        // Protected (P), so inherited entries do not apply: deny everyone (WD) adding a file
        // (0x2, FILE_ADD_FILE), and allow them everything else (FA).
        setAccessList(m_directory, L"D:P(D;;0x2;;;WD)(A;OICI;FA;;;WD)");
    }

    FilesRefusedIn(const FilesRefusedIn&) = delete;
    FilesRefusedIn& operator=(const FilesRefusedIn&) = delete;
    FilesRefusedIn(FilesRefusedIn&&) = delete;
    FilesRefusedIn& operator=(FilesRefusedIn&&) = delete;

    ~FilesRefusedIn() {
        setAccessList(m_directory, L"D:P(A;OICI;FA;;;WD)");
    }

  private:
    std::filesystem::path m_directory;
};

struct HandleCloser {
    void operator()(HANDLE handle) const noexcept {
        CloseHandle(handle);
    }
};

using FileHandle = std::unique_ptr<void, HandleCloser>;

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

    CHECK(fromErrorCode(systemError(ERROR_FILE_NOT_FOUND), Error::ReadFailed) == Error::NotFound);
    CHECK(fromErrorCode(systemError(ERROR_PATH_NOT_FOUND), Error::ReadFailed) == Error::NotFound);
    CHECK(fromErrorCode(systemError(ERROR_ACCESS_DENIED), Error::ReadFailed) ==
          Error::AccessDenied);
    CHECK(fromErrorCode(systemError(ERROR_SHARING_VIOLATION), Error::ReadFailed) ==
          Error::AccessDenied);
    CHECK(fromErrorCode(systemError(ERROR_CRC), Error::ReadFailed) == Error::ReadFailed);
    CHECK(fromErrorCode(systemError(ERROR_DISK_FULL), Error::WriteFailed) == Error::WriteFailed);
    CHECK(fromErrorCode(std::make_error_code(std::errc::no_such_file_or_directory),
                        Error::ReadFailed) == Error::NotFound);
    CHECK(fromErrorCode(std::make_error_code(std::errc::permission_denied), Error::ReadFailed) ==
          Error::AccessDenied);
    CHECK(fromErrorCode(std::make_error_code(std::errc::io_error), Error::ReadFailed) ==
          Error::ReadFailed);
}

TEST_CASE("every io error has a description", "[io]") {
    using real::io::Error;

    CHECK(real::io::toString(Error::NotFound) == "not found");
    CHECK(real::io::toString(Error::AccessDenied) == "access denied");
    CHECK(real::io::toString(Error::NotAFile) == "not a file");
    CHECK(real::io::toString(Error::ReadFailed) == "read failed");
    CHECK(real::io::toString(Error::WriteFailed) == "write failed");
}

TEST_CASE("writeFileAtomically creates a file with the exact bytes", "[io]") {
    const TemporaryDirectory directory;
    const std::filesystem::path path = directory.path() / "data.bin";
    constexpr std::array kBytes{std::byte{0x00}, std::byte{0x0D}, std::byte{0x0A}, std::byte{0x7F},
                                std::byte{0xFF}};

    REQUIRE(real::io::writeFileAtomically(path, kBytes).has_value());

    const auto written = real::io::readFile(path);
    REQUIRE(written.has_value());
    CHECK(std::ranges::equal(*written, kBytes));
    CHECK(entriesIn(directory.path()) == std::vector<std::filesystem::path>{"data.bin"});
}

TEST_CASE("writeFileAtomically writes an empty file", "[io]") {
    const TemporaryDirectory directory;
    const std::filesystem::path path = directory.path() / "empty.bin";

    REQUIRE(real::io::writeFileAtomically(path, {}).has_value());

    const auto written = real::io::readFile(path);
    REQUIRE(written.has_value());
    CHECK(written->empty());
}

TEST_CASE("writeFileAtomically replaces an existing file", "[io]") {
    const TemporaryDirectory directory;
    const std::filesystem::path path = directory.path() / "scene.json";
    writeFile(path, bytesOf("the old contents, longer than the new"));

    REQUIRE(real::io::writeFileAtomically(path, bytesOf("new")).has_value());

    CHECK(real::io::readFile(path) == bytesOf("new"));
    CHECK(entriesIn(directory.path()) == std::vector<std::filesystem::path>{"scene.json"});
}

TEST_CASE("writeFileAtomically writes to a path that is not ASCII", "[io]") {
    const TemporaryDirectory directory;
    // "Łódź/scène.json", in UTF-8: a folder and a file name no single code page holds both of.
    const std::filesystem::path folder =
        directory.path() / real::io::pathFromUtf8("\xC5\x81\xC3\xB3"
                                                  "d\xC5\xBA");
    const std::filesystem::path name = real::io::pathFromUtf8("sc\xC3\xA8ne.json");
    std::filesystem::create_directory(folder);

    REQUIRE(real::io::writeFileAtomically(folder / name, bytesOf("first")).has_value());
    REQUIRE(real::io::writeFileAtomically(folder / name, bytesOf("second")).has_value());

    CHECK(real::io::readFile(folder / name) == bytesOf("second"));
    CHECK(entriesIn(folder) == std::vector<std::filesystem::path>{name});
}

TEST_CASE("writeFileAtomically reports a missing folder as NotFound", "[io]") {
    const TemporaryDirectory directory;

    CHECK(real::io::writeFileAtomically(directory.path() / "missing" / "file.bin", bytesOf("x"))
              .error() == real::io::Error::NotFound);
    CHECK(entriesIn(directory.path()).empty());
}

TEST_CASE("writeFileAtomically reports a directory as NotAFile", "[io]") {
    const TemporaryDirectory directory;
    std::filesystem::create_directory(directory.path() / "folder");

    CHECK(real::io::writeFileAtomically(directory.path() / "folder", bytesOf("x")).error() ==
          real::io::Error::NotAFile);
    CHECK(entriesIn(directory.path()) == std::vector<std::filesystem::path>{"folder"});
}

TEST_CASE("writeFileAtomically leaves a read-only file as it was", "[io]") {
    const TemporaryDirectory directory;
    const std::filesystem::path path = directory.path() / "scene.json";
    writeFile(path, bytesOf("old"));
    REQUIRE(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY) != FALSE);

    const auto result = real::io::writeFileAtomically(path, bytesOf("new"));

    CHECK(result.error() == real::io::Error::AccessDenied);
    CHECK(real::io::readFile(path) == bytesOf("old"));
    // The temporary file was written before the rename failed, so this shows it was removed.
    CHECK(entriesIn(directory.path()) == std::vector<std::filesystem::path>{"scene.json"});
    REQUIRE(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL) != FALSE);
}

TEST_CASE("writeFileAtomically leaves a file another process holds open as it was", "[io]") {
    const TemporaryDirectory directory;
    const std::filesystem::path path = directory.path() / "scene.json";
    writeFile(path, bytesOf("old"));

    {
        // Opened without sharing, as an editor that locks the file would.
        const FileHandle holder(CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                            FILE_ATTRIBUTE_NORMAL, nullptr));
        REQUIRE(holder.get() != INVALID_HANDLE_VALUE);

        CHECK(real::io::writeFileAtomically(path, bytesOf("new")).error() ==
              real::io::Error::AccessDenied);
    }

    CHECK(real::io::readFile(path) == bytesOf("old"));
    CHECK(entriesIn(directory.path()) == std::vector<std::filesystem::path>{"scene.json"});
}

TEST_CASE("writeFileAtomically leaves a folder that refuses new files as it was", "[io]") {
    const TemporaryDirectory directory;
    const std::filesystem::path folder = directory.path() / "locked";
    std::filesystem::create_directory(folder);
    writeFile(folder / "scene.json", bytesOf("old"));

    {
        const FilesRefusedIn refused(folder);

        CHECK(real::io::writeFileAtomically(folder / "scene.json", bytesOf("new")).error() ==
              real::io::Error::AccessDenied);
        CHECK(real::io::writeFileAtomically(folder / "other.json", bytesOf("new")).error() ==
              real::io::Error::AccessDenied);
    }

    CHECK(real::io::readFile(folder / "scene.json") == bytesOf("old"));
    CHECK(entriesIn(folder) == std::vector<std::filesystem::path>{"scene.json"});
}
