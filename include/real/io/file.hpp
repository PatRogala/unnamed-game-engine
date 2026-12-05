#ifndef REAL_IO_FILE_HPP
#define REAL_IO_FILE_HPP

#include "real/io/error.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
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

} // namespace real::io

#endif // REAL_IO_FILE_HPP
