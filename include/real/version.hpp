#ifndef REAL_VERSION_HPP
#define REAL_VERSION_HPP

#include <string_view>

namespace real {

// Returns the engine version as "MAJOR.MINOR.PATCH".
[[nodiscard]] std::string_view version() noexcept;

} // namespace real

#endif // REAL_VERSION_HPP
