#include "real/frame_clock.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>

using namespace std::chrono_literals;

namespace {

// An arbitrary moment; the clock only ever looks at differences between frame starts.
const std::chrono::steady_clock::time_point kStart{1h};

} // namespace

// A frame start earlier than the previous one is an assertion failure, which ends the process,
// so it is not tested here.

TEST_CASE("the first frame has a frame time of zero", "[frame_clock]") {
    real::FrameClock clock;
    REQUIRE(clock.advance(kStart) == 0ns);
}

TEST_CASE("each later frame's time is the time since the previous frame started", "[frame_clock]") {
    real::FrameClock clock;
    static_cast<void>(clock.advance(kStart));
    REQUIRE(clock.advance(kStart + 16ms) == 16ms);
    REQUIRE(clock.advance(kStart + 16ms + 17ms) == 17ms);
    REQUIRE(clock.advance(kStart + 33ms + 1ns) == 1ns);
}

TEST_CASE("a stall is reported in full", "[frame_clock]") {
    real::FrameClock clock;
    static_cast<void>(clock.advance(kStart));
    REQUIRE(clock.advance(kStart + 30s) == 30s);
}

TEST_CASE("two frames starting at the same moment give a frame time of zero", "[frame_clock]") {
    real::FrameClock clock;
    static_cast<void>(clock.advance(kStart));
    REQUIRE(clock.advance(kStart) == 0ns);
}
