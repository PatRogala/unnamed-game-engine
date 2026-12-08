#include "real/io/utf8_path.hpp"

namespace real::io {

// char and char8_t may alias each other's storage, so reading one as the other is well defined.

std::string toUtf8(const std::filesystem::path& path) {
    const std::u8string utf8 = path.u8string();
    return {reinterpret_cast<const char*>(utf8.data()), // NOLINT(*-reinterpret-cast)
            utf8.size()};
}

std::filesystem::path pathFromUtf8(std::string_view utf8) {
    return std::filesystem::path{std::u8string_view{
        reinterpret_cast<const char8_t*>(utf8.data()), // NOLINT(*-reinterpret-cast)
        utf8.size()}};
}

} // namespace real::io
