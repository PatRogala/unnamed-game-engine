#ifndef REAL_SCENE_ERROR_HPP
#define REAL_SCENE_ERROR_HPP

#include <cstdint>
#include <string>
#include <string_view>

namespace real::scene {

// What went wrong when a scene file was saved or loaded. Failures of the io subsystem are restated
// as FileNotFound, FileUnreadable or FileUnwritable; see docs/conventions.md#errors.
enum class ErrorCode : std::uint8_t {
    // Loading: the file, or a folder on its path, does not exist.
    FileNotFound,
    // Loading: the file exists but could not be read.
    FileUnreadable,
    // Saving: the file could not be written; the one it would replace is untouched.
    FileUnwritable,
    // Loading: the file is not valid JSON, or not UTF-8.
    InvalidJson,
    // Loading: the file is of a version newer than this engine reads.
    NewerVersion,
    // Loading: a value the file must hold is not there.
    MissingField,
    // Loading: a value is of the wrong type, or a number is outside its range.
    InvalidValue,
    // Loading: two objects have the same ID.
    DuplicateId,
    // Loading: an object's ID is above the scene's last ID, so a new object could get it again.
    IdAboveLastId,
};

// A short lowercase description, such as "file not found", for log messages.
[[nodiscard]] std::string_view toString(ErrorCode code) noexcept;

// A struct rather than a plain enum, because the user who saves or opens a scene file needs to
// know where in it the problem is (docs/adr/0004-subsystem-error-enums.md).
struct Error {
    ErrorCode code{};
    // One sentence in English, for the user: what is wrong and where, such as
    // "objects[2].transform must be an array of 16 numbers".
    std::string detail;
};

} // namespace real::scene

#endif // REAL_SCENE_ERROR_HPP
