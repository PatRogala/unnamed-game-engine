#include "real/editor/transform_components.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>

using real::editor::composeTransform;
using real::editor::decomposeTransform;
using real::editor::TransformComponents;

namespace {

constexpr double kTolerance = 1e-4;
constexpr glm::vec3 kXAxis{1.0F, 0.0F, 0.0F};
constexpr glm::vec3 kYAxis{0.0F, 1.0F, 0.0F};
constexpr glm::vec3 kZAxis{0.0F, 0.0F, 1.0F};

void requireNear(const glm::vec3& actual, const glm::vec3& expected) {
    for (glm::length_t i = 0; i < 3; ++i) {
        REQUIRE_THAT(static_cast<double>(actual[i]),
                     Catch::Matchers::WithinAbs(static_cast<double>(expected[i]), kTolerance));
    }
}

void requireNear(const glm::mat4& actual, const glm::mat4& expected) {
    for (glm::length_t column = 0; column < 4; ++column) {
        for (glm::length_t row = 0; row < 4; ++row) {
            REQUIRE_THAT(
                static_cast<double>(actual[column][row]),
                Catch::Matchers::WithinAbs(static_cast<double>(expected[column][row]), kTolerance));
        }
    }
}

glm::vec3 transformPoint(const glm::mat4& transform, const glm::vec3& point) {
    return glm::vec3{transform * glm::vec4{point, 1.0F}};
}

} // namespace

TEST_CASE("The identity has no position or rotation and a scale of one", "[editor][transform]") {
    const TransformComponents components = decomposeTransform(glm::mat4{1.0F});

    requireNear(components.position, glm::vec3{0.0F});
    requireNear(components.rotation, glm::vec3{0.0F});
    requireNear(components.scale, glm::vec3{1.0F});
}

TEST_CASE("Composing scales, then rotates, then moves", "[editor][transform]") {
    const glm::mat4 transform = composeTransform({.position = {1.0F, 2.0F, 3.0F},
                                                  .rotation = {0.0F, 90.0F, 0.0F},
                                                  .scale = {2.0F, 1.0F, 1.0F}});

    // +X is stretched to 2 m, turned a quarter counterclockwise about +Y seen from above, to -Z,
    // then moved.
    requireNear(transformPoint(transform, kXAxis), glm::vec3{1.0F, 2.0F, 1.0F});
}

TEST_CASE("Each rotation angle turns counterclockwise looking down its axis",
          "[editor][transform]") {
    requireNear(transformPoint(composeTransform({.rotation = {90.0F, 0.0F, 0.0F}}), kYAxis),
                kZAxis);
    requireNear(transformPoint(composeTransform({.rotation = {0.0F, 90.0F, 0.0F}}), kZAxis),
                kXAxis);
    requireNear(transformPoint(composeTransform({.rotation = {0.0F, 0.0F, 90.0F}}), kXAxis),
                kYAxis);
}

TEST_CASE("The rotation turns about X first, then Y, then Z, about the world's axes",
          "[editor][transform]") {
    const glm::mat4 composed = composeTransform({.rotation = {30.0F, 40.0F, 50.0F}});

    const glm::mat4 expected = glm::rotate(glm::mat4{1.0F}, glm::radians(50.0F), kZAxis) *
                               glm::rotate(glm::mat4{1.0F}, glm::radians(40.0F), kYAxis) *
                               glm::rotate(glm::mat4{1.0F}, glm::radians(30.0F), kXAxis);
    requireNear(composed, expected);
}

TEST_CASE("Decomposing gives back the components a transform was composed from",
          "[editor][transform]") {
    const std::array cases{
        TransformComponents{.position = {1.0F, -2.0F, 3.5F},
                            .rotation = {10.0F, 20.0F, 30.0F},
                            .scale = {1.0F, 2.0F, 3.0F}},
        TransformComponents{.position = {0.0F, 0.0F, 0.0F},
                            .rotation = {-170.0F, 80.0F, 120.0F},
                            .scale = {0.5F, 0.5F, 0.5F}},
        TransformComponents{.position = {-4.0F, 0.25F, 0.0F},
                            .rotation = {0.0F, -45.0F, 0.0F},
                            .scale = {1.0F, 1.0F, 1.0F}},
    };
    for (const TransformComponents& components : cases) {
        const TransformComponents decomposed = decomposeTransform(composeTransform(components));

        requireNear(decomposed.position, components.position);
        requireNear(decomposed.rotation, components.rotation);
        requireNear(decomposed.scale, components.scale);
    }
}

TEST_CASE("Decomposing a quarter turn about Y gives a rotation that composes back to it",
          "[editor][transform]") {
    // At 90 degrees about Y, the X and Z rotations turn about the same axis, so many angles name
    // the same rotation; any of them will do, as long as it composes to the same transform.
    const glm::mat4 transform = composeTransform({.position = {1.0F, 2.0F, 3.0F},
                                                  .rotation = {25.0F, 90.0F, 10.0F},
                                                  .scale = {1.0F, 2.0F, 3.0F}});

    requireNear(composeTransform(decomposeTransform(transform)), transform);
}

TEST_CASE("A mirroring transform decomposes into a negative scale along X", "[editor][transform]") {
    const glm::mat4 mirrored = composeTransform({.position = {1.0F, 0.0F, 0.0F},
                                                 .rotation = {0.0F, 30.0F, 0.0F},
                                                 .scale = {-2.0F, 1.0F, 1.0F}});

    const TransformComponents decomposed = decomposeTransform(mirrored);

    requireNear(decomposed.scale, glm::vec3{-2.0F, 1.0F, 1.0F});
    requireNear(composeTransform(decomposed), mirrored);
}

TEST_CASE("A transform scaled to nothing along an axis decomposes without a rotation",
          "[editor][transform]") {
    const glm::mat4 flattened = composeTransform({.position = {1.0F, 2.0F, 3.0F},
                                                  .rotation = {0.0F, 30.0F, 0.0F},
                                                  .scale = {1.0F, 0.0F, 1.0F}});

    const TransformComponents decomposed = decomposeTransform(flattened);

    requireNear(decomposed.position, glm::vec3{1.0F, 2.0F, 3.0F});
    requireNear(decomposed.rotation, glm::vec3{0.0F});
    requireNear(decomposed.scale, glm::vec3{1.0F, 0.0F, 1.0F});
}
