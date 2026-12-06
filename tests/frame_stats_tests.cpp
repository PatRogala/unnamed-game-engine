#include "real/frame_stats.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <optional>

using namespace std::chrono_literals;

// A window of zero is an assertion failure, which ends the process, so it is not tested here.

namespace {

// The latest summary, failing the test if there is none.
real::FrameSummary latestOf(const real::FrameStats& stats) {
    const std::optional<real::FrameSummary>& latest = stats.latest();
    REQUIRE(latest.has_value());
    return latest.value_or(real::FrameSummary{});
}

} // namespace

TEST_CASE("there is no summary until the frame times fill the window", "[frame_stats]") {
    real::FrameStats stats{100ms};
    REQUIRE_FALSE(stats.latest().has_value());
    for (int frame = 0; frame < 9; ++frame) {
        stats.add({.frameTime = 10ms});
    }
    REQUIRE_FALSE(stats.latest().has_value());
    stats.add({.frameTime = 10ms});
    REQUIRE(stats.latest().has_value());
}

TEST_CASE("a summary has the average and the longest of each time", "[frame_stats]") {
    real::FrameStats stats{100ms};
    stats.add({.frameTime = 20ms, .waitTime = 15ms, .gpuTime = 4ms});
    stats.add({.frameTime = 40ms, .waitTime = 30ms, .gpuTime = 8ms});
    stats.add({.frameTime = 60ms, .waitTime = 54ms, .gpuTime = 6ms});
    const real::FrameSummary summary = latestOf(stats);

    REQUIRE(summary.framesPerSecond == Catch::Approx(25.0));
    REQUIRE(summary.frameTime == real::TimeSummary{.average = 40ms, .longest = 60ms});
    // CPU time is the frame time without the wait: 5, 10 and 6 ms.
    REQUIRE(summary.cpuTime == real::TimeSummary{.average = 7ms, .longest = 10ms});
    REQUIRE(summary.gpuTime == real::TimeSummary{.average = 6ms, .longest = 8ms});
}

TEST_CASE("the GPU time is averaged over the frames that had one", "[frame_stats]") {
    real::FrameStats stats{100ms};
    stats.add({.frameTime = 50ms, .gpuTime = 3ms});
    stats.add({.frameTime = 50ms});
    REQUIRE(latestOf(stats).gpuTime == real::TimeSummary{.average = 3ms, .longest = 3ms});
}

TEST_CASE("a window without any GPU time has none in its summary", "[frame_stats]") {
    real::FrameStats stats{100ms};
    stats.add({.frameTime = 100ms});
    REQUIRE_FALSE(latestOf(stats).gpuTime.has_value());
}

TEST_CASE("a summary stays until the next window is filled", "[frame_stats]") {
    real::FrameStats stats{100ms};
    stats.add({.frameTime = 100ms, .gpuTime = 2ms});
    stats.add({.frameTime = 40ms, .gpuTime = 9ms});
    REQUIRE(latestOf(stats).frameTime.average == 100ms);

    stats.add({.frameTime = 60ms});
    // The new window starts from scratch: only its own two frames count.
    const real::FrameSummary summary = latestOf(stats);
    REQUIRE(summary.frameTime.average == 50ms);
    REQUIRE(summary.gpuTime == real::TimeSummary{.average = 9ms, .longest = 9ms});
}

TEST_CASE("a stall is published at once", "[frame_stats]") {
    real::FrameStats stats{100ms};
    stats.add({.frameTime = 10ms});
    stats.add({.frameTime = 30s});
    REQUIRE(latestOf(stats).frameTime.longest == 30s);
}

TEST_CASE("a frame time of zero is left out", "[frame_stats]") {
    real::FrameStats stats{100ms};
    stats.add({.frameTime = 0ns, .gpuTime = 50ms});
    stats.add({.frameTime = 100ms});
    const real::FrameSummary summary = latestOf(stats);
    REQUIRE(summary.framesPerSecond == Catch::Approx(10.0));
    REQUIRE_FALSE(summary.gpuTime.has_value());
}

TEST_CASE("a wait longer than the frame time gives a CPU time of zero", "[frame_stats]") {
    real::FrameStats stats{100ms};
    stats.add({.frameTime = 100ms, .waitTime = 101ms});
    REQUIRE(latestOf(stats).cpuTime.average == 0ns);
}
