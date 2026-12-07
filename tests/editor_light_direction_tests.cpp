#include "real/editor/light_direction.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <numbers>

namespace {

constexpr double kTolerance = 1e-5;
constexpr float kPi = std::numbers::pi_v<float>;

void requireNear(float actual, float expected) {
    REQUIRE_THAT(static_cast<double>(actual),
                 Catch::Matchers::WithinAbs(static_cast<double>(expected), kTolerance));
}

void requireNear(const glm::vec3& actual, const glm::vec3& expected) {
    requireNear(actual.x, expected.x);
    requireNear(actual.y, expected.y);
    requireNear(actual.z, expected.z);
}

} // namespace

TEST_CASE("A light straight overhead travels straight down, whatever its azimuth",
          "[editor][light_direction]") {
    for (const float azimuth : {0.0F, 1.0F, kPi, 5.0F}) {
        requireNear(real::editor::lightDirection(kPi / 2.0F, azimuth), {0.0F, -1.0F, 0.0F});
    }
}

TEST_CASE("A light on the horizon travels level", "[editor][light_direction]") {
    // Azimuth 0 puts the light towards -Z, so its light travels towards +Z.
    requireNear(real::editor::lightDirection(0.0F, 0.0F), {0.0F, 0.0F, 1.0F});
}

TEST_CASE("Azimuth turns the light clockwise seen from above, from -Z towards +X",
          "[editor][light_direction]") {
    // Towards +X, then +Z, then -X: the light travels the opposite way.
    requireNear(real::editor::lightDirection(0.0F, kPi / 2.0F), {-1.0F, 0.0F, 0.0F});
    requireNear(real::editor::lightDirection(0.0F, kPi), {0.0F, 0.0F, -1.0F});
    requireNear(real::editor::lightDirection(0.0F, 3.0F * kPi / 2.0F), {1.0F, 0.0F, 0.0F});
}

TEST_CASE("Elevation lifts the light above the horizon", "[editor][light_direction]") {
    const float elevation = kPi / 6.0F;
    const glm::vec3 direction = real::editor::lightDirection(elevation, kPi / 2.0F);

    // 30 degrees up, towards +X: its light comes down at that angle, travelling towards -X.
    requireNear(direction, {-std::numbers::sqrt3_v<float> / 2.0F, -0.5F, 0.0F});
}

TEST_CASE("The direction is always one unit long", "[editor][light_direction]") {
    for (const float elevation : {0.0F, 0.3F, kPi / 4.0F, 1.2F, kPi / 2.0F}) {
        for (const float azimuth : {0.0F, 0.7F, 2.0F, 4.0F, 2.0F * kPi}) {
            requireNear(glm::length(real::editor::lightDirection(elevation, azimuth)), 1.0F);
        }
    }
}
