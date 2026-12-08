#include "real/editor/stats_overlay.hpp"
#include "real/frame_stats.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <optional>
#include <string>
#include <vector>

using namespace std::chrono_literals;

TEST_CASE("The stats overlay shows dashes for what has not been measured",
          "[editor][stats_overlay]") {
    CHECK(real::editor::statsOverlayLines(std::nullopt, true) ==
          std::vector<std::string>{"  -- FPS     -- ms", "CPU     -- ms  max     --",
                                   "GPU     -- ms  max     --"});
}

TEST_CASE("The stats overlay shows times in milliseconds, aligned with the dashes",
          "[editor][stats_overlay]") {
    const real::FrameSummary summary{.framesPerSecond = 59.6,
                                     .frameTime = {.average = 16'780us, .longest = 20ms},
                                     .cpuTime = {.average = 2'500us, .longest = 3'130us},
                                     .gpuTime =
                                         real::TimeSummary{.average = 4ms, .longest = 12'340us}};

    CHECK(real::editor::statsOverlayLines(summary, true) ==
          std::vector<std::string>{"  60 FPS  16.78 ms", "CPU   2.50 ms  max   3.13",
                                   "GPU   4.00 ms  max  12.34"});
}

TEST_CASE("The stats overlay shows dashes for a GPU time that was not measured",
          "[editor][stats_overlay]") {
    const real::FrameSummary summary{.framesPerSecond = 100.0,
                                     .frameTime = {.average = 10ms, .longest = 10ms},
                                     .cpuTime = {.average = 1ms, .longest = 1ms},
                                     .gpuTime = std::nullopt};

    CHECK(real::editor::statsOverlayLines(summary, true).back() == "GPU     -- ms  max     --");
}

TEST_CASE("The stats overlay says when vsync is off", "[editor][stats_overlay]") {
    const std::vector<std::string> lines = real::editor::statsOverlayLines(std::nullopt, false);

    REQUIRE(lines.size() == 4);
    CHECK(lines.back() == "vsync off");
}
