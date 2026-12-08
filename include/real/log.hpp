#ifndef REAL_LOG_HPP
#define REAL_LOG_HPP

// Logging for engine code. Every message has a log category (the subsystem it comes from)
// and a log level (how severe it is):
//
//   REAL_LOG_INFO(Core, "loaded {} meshes from {}", count, io::toUtf8(path));
//
// The category is a name from real::log::Category without its prefix. The format string
// uses std::format syntax and is checked at compile time. Each category drops messages below
// its minimum level, set with real::log::setLevel(). Unlike a disabled REAL_ASSERT, a dropped
// message still evaluates its arguments.
//
// Messages are written synchronously to stderr and to the debugger output. A failed
// assertion does not go through logging; see real/assert.hpp.

#include <spdlog/spdlog.h>

#include <cstdint>

namespace real::log {

// One category per engine subsystem that logs, plus one for the application built on the
// engine. Add a category when a subsystem that logs is added. Its name in the output is set in
// log.cpp.
enum class Category : std::uint8_t {
    Core,
    Platform,
    Render,
    ToolUi,
    Asset,
    Editor,
    Application,
};

enum class Level : std::uint8_t {
    Trace,
    Debug,
    Info,
    Warn,
    Error,
    Critical,
};

// Messages below `minimum` in `category` are dropped. Each category starts at Debug in builds
// without NDEBUG and at Info otherwise.
void setLevel(Category category, Level minimum);

[[nodiscard]] Level level(Category category);

namespace detail {

// The category's logger. Created on first use and destroyed after main() returns, so
// logging from the destructor of a static object is not supported.
[[nodiscard]] spdlog::logger& logger(Category category);

} // namespace detail

} // namespace real::log

// NOLINTBEGIN(cppcoreguidelines-macro-usage): only a macro can record the caller's file and
// line while also forwarding a compile-time-checked format string and its arguments.
#define REAL_DETAIL_LOG(category, level, ...)                                                      \
    SPDLOG_LOGGER_CALL(&::real::log::detail::logger(::real::log::Category::category), level,       \
                       __VA_ARGS__)

#define REAL_LOG_TRACE(category, ...) REAL_DETAIL_LOG(category, ::spdlog::level::trace, __VA_ARGS__)
#define REAL_LOG_DEBUG(category, ...) REAL_DETAIL_LOG(category, ::spdlog::level::debug, __VA_ARGS__)
#define REAL_LOG_INFO(category, ...) REAL_DETAIL_LOG(category, ::spdlog::level::info, __VA_ARGS__)
#define REAL_LOG_WARN(category, ...) REAL_DETAIL_LOG(category, ::spdlog::level::warn, __VA_ARGS__)
#define REAL_LOG_ERROR(category, ...) REAL_DETAIL_LOG(category, ::spdlog::level::err, __VA_ARGS__)
#define REAL_LOG_CRITICAL(category, ...)                                                           \
    REAL_DETAIL_LOG(category, ::spdlog::level::critical, __VA_ARGS__)
// NOLINTEND(cppcoreguidelines-macro-usage)

#endif // REAL_LOG_HPP
