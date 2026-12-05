#include "real/log.hpp"

#include <catch2/catch_test_macros.hpp>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/ostream_sink.h>

#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

// Replaces a category's sinks with one that records into a string, and restores the sinks and
// the level afterwards, so tests neither print nor affect each other.
class CapturedLog {
  public:
    explicit CapturedLog(real::log::Category category)
        : m_category(category), m_logger(real::log::detail::logger(category)),
          m_originalSinks(m_logger.sinks()), m_originalLevel(real::log::level(category)) {
        auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(m_output);
        // An explicit "\n" line ending, because spdlog's default on Windows is "\r\n".
        sink->set_formatter(std::make_unique<spdlog::pattern_formatter>(
            "%n|%l|%s|%v", spdlog::pattern_time_type::local, "\n"));
        m_logger.sinks() = {std::move(sink)};
    }

    CapturedLog(const CapturedLog&) = delete;
    CapturedLog& operator=(const CapturedLog&) = delete;
    CapturedLog(CapturedLog&&) = delete;
    CapturedLog& operator=(CapturedLog&&) = delete;

    ~CapturedLog() {
        m_logger.sinks() = m_originalSinks;
        real::log::setLevel(m_category, m_originalLevel);
    }

    [[nodiscard]] std::string text() const {
        return m_output.str();
    }

  private:
    real::log::Category m_category;
    spdlog::logger& m_logger;
    std::vector<spdlog::sink_ptr> m_originalSinks;
    real::log::Level m_originalLevel;
    std::ostringstream m_output;
};

} // namespace

TEST_CASE("a message records its category, level, call site, and formatted text", "[log]") {
    const CapturedLog core(real::log::Category::Core);
    const CapturedLog platform(real::log::Category::Platform);

    REAL_LOG_WARN(Core, "{} of {} assets missing", 2, 5);
    REAL_LOG_INFO(Platform, "window opened");

    CHECK(core.text() == "core|warning|log_tests.cpp|2 of 5 assets missing\n");
    CHECK(platform.text() == "platform|info|log_tests.cpp|window opened\n");
}

TEST_CASE("a category drops messages below its minimum level", "[log]") {
    const CapturedLog core(real::log::Category::Core);
    real::log::setLevel(real::log::Category::Core, real::log::Level::Warn);

    REAL_LOG_INFO(Core, "dropped");
    REAL_LOG_ERROR(Core, "kept");

    CHECK(core.text() == "core|error|log_tests.cpp|kept\n");
}

TEST_CASE("setting one category's level leaves the others unchanged", "[log]") {
    const CapturedLog core(real::log::Category::Core);
    const CapturedLog platform(real::log::Category::Platform);
    const real::log::Level platformLevel = real::log::level(real::log::Category::Platform);

    real::log::setLevel(real::log::Category::Core, real::log::Level::Critical);

    CHECK(real::log::level(real::log::Category::Core) == real::log::Level::Critical);
    CHECK(real::log::level(real::log::Category::Platform) == platformLevel);
}

TEST_CASE("categories start at debug without NDEBUG and at info otherwise", "[log]") {
#ifdef NDEBUG
    constexpr real::log::Level kExpected = real::log::Level::Info;
#else
    constexpr real::log::Level kExpected = real::log::Level::Debug;
#endif
    CHECK(real::log::level(real::log::Category::Core) == kExpected);
    CHECK(real::log::level(real::log::Category::Platform) == kExpected);
}
