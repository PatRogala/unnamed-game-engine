#ifndef REAL_TOOL_UI_ERROR_HPP
#define REAL_TOOL_UI_ERROR_HPP

#include <cstdint>
#include <string_view>

namespace real::tool_ui {

// The recoverable failures the tool UI subsystem reports. What went wrong is logged under the
// ToolUi log category where it happens.
enum class Error : std::uint8_t {
    InitFailed,
};

// A short lowercase description, such as "init failed", for log messages.
[[nodiscard]] std::string_view toString(Error error) noexcept;

} // namespace real::tool_ui

#endif // REAL_TOOL_UI_ERROR_HPP
