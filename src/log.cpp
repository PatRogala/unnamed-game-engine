#include "real/log.hpp"

#include "real/assert.hpp"

#include <spdlog/common.h>
#include <spdlog/sinks/msvc_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

namespace real::log {
namespace {

// [14:02:31.457] [core] [info] Loaded config  (config.cpp:42)
// %^ and %$ mark the part the console colors by level.
constexpr const char* kPattern = "[%H:%M:%S.%e] [%n] [%^%l%$] %v  (%s:%#)";

#ifdef NDEBUG
constexpr Level kDefaultLevel = Level::Info;
#else
constexpr Level kDefaultLevel = Level::Debug;
#endif

spdlog::level::level_enum toSpdlog(Level level) {
    switch (level) {
    case Level::Trace:
        return spdlog::level::trace;
    case Level::Debug:
        return spdlog::level::debug;
    case Level::Info:
        return spdlog::level::info;
    case Level::Warn:
        return spdlog::level::warn;
    case Level::Error:
        return spdlog::level::err;
    case Level::Critical:
        return spdlog::level::critical;
    }
    REAL_UNREACHABLE();
}

Level fromSpdlog(spdlog::level::level_enum level) {
    switch (level) {
    case spdlog::level::trace:
        return Level::Trace;
    case spdlog::level::debug:
        return Level::Debug;
    case spdlog::level::info:
        return Level::Info;
    case spdlog::level::warn:
        return Level::Warn;
    case spdlog::level::err:
        return Level::Error;
    case spdlog::level::critical:
        return Level::Critical;
    case spdlog::level::off:
    case spdlog::level::n_levels:
        break;
    }
    REAL_UNREACHABLE();
}

// The loggers are not added to spdlog's global registry, so spdlog::get() and spdlog's
// default logger never see them: engine code logs only through REAL_LOG_*.
std::shared_ptr<spdlog::logger> createLogger(std::string name) {
    static const std::array<spdlog::sink_ptr, 2> sinks = [] {
        std::array<spdlog::sink_ptr, 2> result{
            std::make_shared<spdlog::sinks::stderr_color_sink_mt>(),
            std::make_shared<spdlog::sinks::msvc_sink_mt>(),
        };
        for (const spdlog::sink_ptr& sink : result) {
            sink->set_pattern(kPattern);
        }
        return result;
    }();

    auto logger = std::make_shared<spdlog::logger>(std::move(name), sinks.begin(), sinks.end());
    logger->set_level(toSpdlog(kDefaultLevel));
    return logger;
}

std::size_t indexOf(Category category) {
    return static_cast<std::size_t>(std::to_underlying(category));
}

} // namespace

void setLevel(Category category, Level minimum) {
    detail::logger(category).set_level(toSpdlog(minimum));
}

Level level(Category category) {
    return fromSpdlog(detail::logger(category).level());
}

namespace detail {

spdlog::logger& logger(Category category) {
    // Indexed by Category, so the order must match the enum.
    static const std::array<std::shared_ptr<spdlog::logger>, 7> loggers{
        createLogger("core"),        createLogger("platform"), createLogger("render"),
        createLogger("tool_ui"),     createLogger("asset"),    createLogger("editor"),
        createLogger("application"),
    };
    const std::size_t index = indexOf(category);
    REAL_ASSERT(index < loggers.size(), "every Category needs a logger");
    return *loggers.at(index);
}

} // namespace detail

} // namespace real::log
