#ifndef REAL_IO_FILE_HPP
#define REAL_IO_FILE_HPP

#include "real/io/error.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <vector>

namespace real::io {

// Reads the whole file at `path`. An empty file gives an empty vector.
//
//   NotFound      the path, or a directory on it, does not exist
//   AccessDenied  the operating system refused access, including because another process
//                 holds the file open without sharing it
//   NotAFile      the path names a directory or another non-regular file
//   ReadFailed    anything else
[[nodiscard]] std::expected<std::vector<std::byte>, Error>
readFile(const std::filesystem::path& path);

// Replaces the file at `path` with `bytes`, or creates it. The bytes are written to a temporary
// file in the same folder, flushed to disk, then renamed over the target, so a crash or failure
// at any point leaves either the old file or the new one, never a mix. On failure the target is
// untouched and the temporary file is removed. The replaced file's attributes and permissions
// are not carried over.
//
//   NotFound      the folder does not exist
//   AccessDenied  the operating system refused to create the temporary file or to replace the
//                 target, including because it is read-only or another process holds it open
//   NotAFile      the path names a directory or another non-regular file
//   WriteFailed   anything else
[[nodiscard]] std::expected<void, Error> writeFileAtomically(const std::filesystem::path& path,
                                                             std::span<const std::byte> bytes);

} // namespace real::io

#endif // REAL_IO_FILE_HPP
