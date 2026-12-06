#ifndef REAL_FRAME_CLOCK_HPP
#define REAL_FRAME_CLOCK_HPP

#include <chrono>
#include <optional>

namespace real {

// Measures frame time (see CONTEXT.md). The application reads the clock itself and passes the
// result in, which keeps the rules testable with made-up time points:
//
//   real::FrameClock clock;
//   while (running) {
//       const auto frameTime = clock.advance(std::chrono::steady_clock::now());
//       ...
//   }
class FrameClock {
  public:
    // Starts a new frame at frameStart and returns its frame time: zero for the first frame,
    // otherwise the time since the previous frame started. A long stall is returned in full.
    // frameStart must not be earlier than the previous frame's start.
    [[nodiscard]] std::chrono::nanoseconds
    advance(std::chrono::steady_clock::time_point frameStart);

  private:
    std::optional<std::chrono::steady_clock::time_point> m_previousFrameStart;
};

} // namespace real

#endif // REAL_FRAME_CLOCK_HPP
