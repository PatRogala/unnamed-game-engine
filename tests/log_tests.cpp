#include "real/log.hpp"

#include <catch2/catch_test_macros.hpp>

#include "captured_log.hpp"

TEST_CASE("a message records its category, level, call site, and formatted text", "[log]") {
    const real::tests::CapturedLog core(real::log::Category::Core);
    const real::tests::CapturedLog platform(real::log::Category::Platform);

    REAL_LOG_WARN(Core, "{} of {} assets missing", 2, 5);
    REAL_LOG_INFO(Platform, "window opened");

    CHECK(core.text() == "core|warning|log_tests.cpp|2 of 5 assets missing\n");
    CHECK(platform.text() == "platform|info|log_tests.cpp|window opened\n");
}

TEST_CASE("a category drops messages below its minimum level", "[log]") {
    const real::tests::CapturedLog core(real::log::Category::Core);
    real::log::setLevel(real::log::Category::Core, real::log::Level::Warn);

    REAL_LOG_INFO(Core, "dropped");
    REAL_LOG_ERROR(Core, "kept");

    CHECK(core.text() == "core|error|log_tests.cpp|kept\n");
}

TEST_CASE("setting one category's level leaves the others unchanged", "[log]") {
    const real::tests::CapturedLog core(real::log::Category::Core);
    const real::tests::CapturedLog platform(real::log::Category::Platform);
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
