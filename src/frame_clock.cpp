#include "real/frame_clock.hpp"

#include "real/assert.hpp"

namespace real {

std::chrono::nanoseconds FrameClock::advance(std::chrono::steady_clock::time_point frameStart) {
    const auto previous = m_previousFrameStart.value_or(frameStart);
    REAL_ASSERT(frameStart >= previous, "frame start is earlier than the previous one");
    m_previousFrameStart = frameStart;
    return frameStart - previous;
}

} // namespace real
