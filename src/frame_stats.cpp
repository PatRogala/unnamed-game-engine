#include "real/frame_stats.hpp"

#include "real/assert.hpp"

#include <algorithm>

namespace real {

FrameStats::FrameStats(std::chrono::nanoseconds window) : m_window(window) {
    REAL_ASSERT(window > std::chrono::nanoseconds{0}, "the window must be longer than zero");
}

void FrameStats::add(const FrameTimings& timings) {
    if (timings.frameTime <= std::chrono::nanoseconds{0}) {
        return;
    }
    m_frameTime.add(timings.frameTime);
    // Clamped at zero, so that a wait measured slightly longer than the frame time it lies in does
    // not give a negative CPU time.
    m_cpuTime.add(std::max(timings.frameTime - timings.waitTime, std::chrono::nanoseconds{0}));
    if (timings.gpuTime) {
        m_gpuTime.add(*timings.gpuTime);
    }
    if (m_frameTime.total >= m_window) {
        publish();
    }
}

void FrameStats::Accumulator::add(std::chrono::nanoseconds time) {
    total += time;
    longest = std::max(longest, time);
    ++count;
}

TimeSummary FrameStats::Accumulator::summary() const {
    REAL_ASSERT(count > 0, "a summary needs at least one time");
    return {.average = total / count, .longest = longest};
}

void FrameStats::publish() {
    const double seconds = std::chrono::duration<double>(m_frameTime.total).count();
    m_latest = FrameSummary{
        .framesPerSecond = static_cast<double>(m_frameTime.count) / seconds,
        .frameTime = m_frameTime.summary(),
        .cpuTime = m_cpuTime.summary(),
        .gpuTime = m_gpuTime.count > 0 ? std::optional{m_gpuTime.summary()} : std::nullopt,
    };
    m_frameTime = {};
    m_cpuTime = {};
    m_gpuTime = {};
}

} // namespace real
