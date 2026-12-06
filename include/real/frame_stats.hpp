#ifndef REAL_FRAME_STATS_HPP
#define REAL_FRAME_STATS_HPP

#include <chrono>
#include <optional>

namespace real {

// What was measured in one frame, for FrameStats::add().
struct FrameTimings {
    // The frame's frame time (see CONTEXT.md).
    std::chrono::nanoseconds frameTime{0};
    // How long the CPU waited for the GPU or the display during this frame time: the wait the
    // renderer reported for the previous frame. CPU time is the frame time without it.
    std::chrono::nanoseconds waitTime{0};
    // A GPU time the renderer reported during this frame, which belongs to a frame one or two
    // frames earlier; empty if it reported none.
    // The initializer lets timings be described without clang warning that gpuTime is missing;
    // clang-tidy calls it redundant.
    std::optional<std::chrono::nanoseconds> gpuTime{}; // NOLINT(readability-redundant-member-init)
};

// The average and the longest of one kind of time over a summary's frames.
struct TimeSummary {
    std::chrono::nanoseconds average{0};
    std::chrono::nanoseconds longest{0};

    friend bool operator==(const TimeSummary&, const TimeSummary&) = default;
};

// The frames of one window of time, summed up.
struct FrameSummary {
    double framesPerSecond = 0.0;
    TimeSummary frameTime;
    TimeSummary cpuTime;
    // Empty if no frame of the window had a GPU time.
    std::optional<TimeSummary> gpuTime;
};

// Turns the timings of every frame into summaries steady enough to read: it collects frames
// until their frame times add up to the window, then publishes their summary and starts over.
// Like FrameClock, it never reads the clock itself, so tests can pass in made-up timings.
//
//   real::FrameStats stats;
//   while (running) {
//       ...
//       stats.add({.frameTime = frameTime, .waitTime = previousWait, .gpuTime = gpuTime});
//       if (const auto& summary = stats.latest()) { ... }
//   }
class FrameStats {
  public:
    static constexpr std::chrono::nanoseconds kDefaultWindow = std::chrono::milliseconds{500};

    // window must be longer than zero.
    explicit FrameStats(std::chrono::nanoseconds window = kDefaultWindow);

    // Adds one frame. A frame time of zero, such as the first frame's, measured nothing and is
    // left out. A long stall fills the window by itself and is published at once.
    void add(const FrameTimings& timings);

    // The summary of the most recent window that was filled; empty until the first one is.
    [[nodiscard]] const std::optional<FrameSummary>& latest() const noexcept {
        return m_latest;
    }

  private:
    // Running totals of one kind of time over the frames collected so far.
    struct Accumulator {
        std::chrono::nanoseconds total{0};
        std::chrono::nanoseconds longest{0};
        long long count = 0;

        void add(std::chrono::nanoseconds time);
        [[nodiscard]] TimeSummary summary() const;
    };

    void publish();

    std::chrono::nanoseconds m_window;
    Accumulator m_frameTime;
    Accumulator m_cpuTime;
    Accumulator m_gpuTime;
    std::optional<FrameSummary> m_latest;
};

} // namespace real

#endif // REAL_FRAME_STATS_HPP
