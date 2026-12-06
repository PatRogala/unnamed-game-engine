#ifndef REAL_TESTS_CAPTURED_LOG_HPP
#define REAL_TESTS_CAPTURED_LOG_HPP

#include "real/log.hpp"

#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/ostream_sink.h>

#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace real::tests {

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

} // namespace real::tests

#endif // REAL_TESTS_CAPTURED_LOG_HPP
