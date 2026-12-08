#include "real/editor/inspector.hpp"
#include "real/editor/transform_components.hpp"
#include "real/scene/scene.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

// showInspector() needs a tool UI; checked by hand.

using real::editor::composeTransform;
using real::editor::decomposeTransform;
using real::editor::InspectedTransform;
using real::editor::TransformComponents;
using real::scene::ObjectId;

namespace {

constexpr ObjectId kCrate{1};
constexpr ObjectId kLamp{2};

// Composes to the same transform as a rotation of -160 degrees, which is what decomposing gives.
const TransformComponents kTurnedPast180{
    .position = {1.0F, 0.0F, 0.0F}, .rotation = {0.0F, 0.0F, 200.0F}, .scale = {1.0F, 1.0F, 1.0F}};

} // namespace

TEST_CASE("The inspector shows a transform it has not set decomposed", "[editor][inspector]") {
    InspectedTransform inspected;
    const glm::mat4 transform = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, 2.0F, 3.0F});

    CHECK(inspected.components(kCrate, transform) == decomposeTransform(transform));
}

TEST_CASE("An edit gives the transform the components compose to", "[editor][inspector]") {
    InspectedTransform inspected;

    CHECK(inspected.edit(kCrate, kTurnedPast180) == composeTransform(kTurnedPast180));
}

TEST_CASE("The inspector keeps showing the components it set", "[editor][inspector]") {
    InspectedTransform inspected;
    const glm::mat4 transform = inspected.edit(kCrate, kTurnedPast180);

    CHECK(inspected.components(kCrate, transform) == kTurnedPast180);
}

TEST_CASE("The inspector decomposes again once the transform changes elsewhere",
          "[editor][inspector]") {
    InspectedTransform inspected;
    (void)inspected.edit(kCrate, kTurnedPast180);
    const glm::mat4 moved = glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 5.0F, 0.0F});

    CHECK(inspected.components(kCrate, moved) == decomposeTransform(moved));
}

TEST_CASE("The inspector decomposes again for another object with the same transform",
          "[editor][inspector]") {
    InspectedTransform inspected;
    const glm::mat4 transform = inspected.edit(kCrate, kTurnedPast180);

    CHECK(inspected.components(kLamp, transform) == decomposeTransform(transform));
}
