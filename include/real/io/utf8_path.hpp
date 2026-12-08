#ifndef REAL_IO_UTF8_PATH_HPP
#define REAL_IO_UTF8_PATH_HPP

#include <filesystem>
#include <string>
#include <string_view>

namespace real::io {

// The path as UTF-8 text, for logs, the tool UI and names. Use it instead of path.string(), which
// on Windows converts to the system's code page: it throws for characters the code page cannot
// hold and gives text that UTF-8 readers, such as Dear ImGui, show wrongly.
[[nodiscard]] std::string toUtf8(const std::filesystem::path& path);

// The path written in utf8, as SDL and glTF files give them. A path built from a plain char string
// would read it in the system's code page instead.
[[nodiscard]] std::filesystem::path pathFromUtf8(std::string_view utf8);

} // namespace real::io

#endif // REAL_IO_UTF8_PATH_HPP
