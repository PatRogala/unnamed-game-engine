#include "real/editor/framing.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cmath>
#include <numbers>

// Invalid arguments are assertion failures, which end the process, so they are not tested here.

using real::editor::Bounds;
using real::editor::PlacedBox;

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

// One metre across, centred on its local origin.
constexpr Bounds kUnitBox{.min = {-0.5F, -0.5F, -0.5F}, .max = {0.5F, 0.5F, 0.5F}};

} // namespace

TEST_CASE("A box placed without a transform is its own bounds", "[editor][framing]") {
    const Bounds box{.min = {-1.0F, 2.0F, -3.0F}, .max = {4.0F, 5.0F, 6.0F}};
    const std::array boxes{PlacedBox{.box = box}};

    const Bounds bounds = real::editor::boundsOf(boxes);

    requireNear(bounds.min, box.min);
    requireNear(bounds.max, box.max);
}

TEST_CASE("A placed box's bounds hold its moved, turned and scaled corners", "[editor][framing]") {
    // A quarter turn would only swap the box's sides; an eighth turn about +Y puts its corners on
    // the x and z axes, half a diagonal from its centre.
    const glm::mat4 transform =
        glm::scale(glm::rotate(glm::translate(glm::mat4{1.0F}, {10.0F, 1.0F, -2.0F}), kPi / 4.0F,
                               {0.0F, 1.0F, 0.0F}),
                   {2.0F, 3.0F, 2.0F});
    const std::array boxes{PlacedBox{.box = kUnitBox, .transform = transform}};

    const Bounds bounds = real::editor::boundsOf(boxes);

    const float halfDiagonal = std::numbers::sqrt2_v<float>;
    requireNear(bounds.min, {10.0F - halfDiagonal, 1.0F - 1.5F, -2.0F - halfDiagonal});
    requireNear(bounds.max, {10.0F + halfDiagonal, 1.0F + 1.5F, -2.0F + halfDiagonal});
}

TEST_CASE("The bounds of several placed boxes hold all of them", "[editor][framing]") {
    const std::array boxes{
        PlacedBox{.box = kUnitBox,
                  .transform = glm::translate(glm::mat4{1.0F}, {-3.0F, 0.5F, 0.0F})},
        PlacedBox{.box = kUnitBox,
                  .transform = glm::translate(glm::mat4{1.0F}, {2.0F, 4.0F, 1.0F})},
        PlacedBox{.box = {.min = {0.0F, -2.0F, -5.0F}, .max = {0.0F, -2.0F, -5.0F}}},
    };

    const Bounds bounds = real::editor::boundsOf(boxes);

    requireNear(bounds.min, {-3.5F, -2.0F, -5.0F});
    requireNear(bounds.max, {2.5F, 4.5F, 1.5F});
}

TEST_CASE("Framing puts the pivot at the centre of the bounds", "[editor][framing]") {
    const Bounds bounds{.min = {1.0F, 0.0F, -4.0F}, .max = {3.0F, 0.06F, -2.0F}};

    const real::editor::Framing framing = real::editor::frameBounds(bounds, kPi / 3.0F, 1.5F);

    requireNear(framing.pivot, {2.0F, 0.03F, -3.0F});
}

TEST_CASE("Framing stands back until the sphere around the bounds touches the narrower edges",
          "[editor][framing]") {
    // A cube two metres across: the sphere around it has a radius of sqrt(3).
    const Bounds bounds{.min = {-1.0F, -1.0F, -1.0F}, .max = {1.0F, 1.0F, 1.0F}};
    const float radius = std::numbers::sqrt3_v<float>;
    const float verticalFieldOfView = kPi / 3.0F;

    SECTION("in a view wider than it is tall, the vertical angle is narrower") {
        const real::editor::Framing framing =
            real::editor::frameBounds(bounds, verticalFieldOfView, 16.0F / 9.0F);
        // The sphere touches the top and bottom edges: sin(30 degrees) = radius / distance.
        requireNear(framing.pivotDistance, 2.0F * radius);
    }

    SECTION("in a view taller than it is wide, the horizontal angle is narrower") {
        const float aspectRatio = 0.5F;
        const real::editor::Framing framing =
            real::editor::frameBounds(bounds, verticalFieldOfView, aspectRatio);
        const float halfHorizontal = std::atan(std::tan(verticalFieldOfView / 2.0F) * aspectRatio);
        requireNear(framing.pivotDistance, radius / std::sin(halfHorizontal));
        REQUIRE(framing.pivotDistance > 2.0F * radius);
    }
}

TEST_CASE("Framing a box a few centimetres across stands a few centimetres back",
          "[editor][framing]") {
    // About the size of the Avocado sample model.
    const Bounds bounds{.min = {-0.02F, 0.0F, -0.015F}, .max = {0.02F, 0.06F, 0.015F}};

    const real::editor::Framing framing = real::editor::frameBounds(bounds, kPi / 3.0F, 1.0F);

    const float radius = glm::length(glm::vec3{0.04F, 0.06F, 0.03F}) / 2.0F;
    requireNear(framing.pivotDistance, 2.0F * radius);
}

TEST_CASE("Framing a box with no extent stands at the pivot", "[editor][framing]") {
    const Bounds point{.min = {1.0F, 2.0F, 3.0F}, .max = {1.0F, 2.0F, 3.0F}};

    const real::editor::Framing framing = real::editor::frameBounds(point, kPi / 3.0F, 1.0F);

    requireNear(framing.pivot, point.min);
    requireNear(framing.pivotDistance, 0.0F);
}
