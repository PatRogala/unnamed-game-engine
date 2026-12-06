#include "real/render/camera.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/matrix.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cmath>
#include <numbers>

// The camera's matrices, checked against values worked out by hand from the conventions in
// docs/math-conventions.md and docs/adr/0014-camera-and-transforms-on-the-gpu.md.

namespace {

constexpr double kTolerance = 1e-5;

// tan(fieldOfView / 2) == 1, so a view-space point (x, y, z) projects to NDC
// (x / (-z * aspect), y / -z).
constexpr float kRightAngle = std::numbers::pi_v<float> / 2.0F;
constexpr float kAspect = 2.0F;
constexpr float kNear = 0.1F;

void requireNear(float actual, float expected) {
    REQUIRE_THAT(static_cast<double>(actual),
                 Catch::Matchers::WithinAbs(static_cast<double>(expected), kTolerance));
}

void requireNear(const glm::vec4& actual, const glm::vec4& expected) {
    requireNear(actual.x, expected.x);
    requireNear(actual.y, expected.y);
    requireNear(actual.z, expected.z);
    requireNear(actual.w, expected.w);
}

void requireNear(const glm::mat4& actual, const glm::mat4& expected) {
    for (glm::mat4::length_type column = 0; column < glm::mat4::length(); ++column) {
        requireNear(actual[column], expected[column]);
    }
}

real::render::Camera rightAngleCamera() {
    return {.verticalFieldOfView = kRightAngle, .nearPlane = kNear};
}

glm::vec4 toClip(const glm::vec3& viewPoint) {
    return real::render::clipFromView(rightAngleCamera(), kAspect) * glm::vec4{viewPoint, 1.0F};
}

glm::vec3 toNdc(const glm::vec3& viewPoint) {
    const glm::vec4 clip = toClip(viewPoint);
    return glm::vec3{clip} / clip.w;
}

} // namespace

TEST_CASE("A default camera sits at the origin facing -Z", "[render][camera]") {
    requireNear(real::render::viewFromWorld({}), glm::mat4{1.0F});
}

TEST_CASE("The view matrix moves the world opposite to the camera", "[render][camera]") {
    const real::render::Camera camera{.position = {0.0F, 0.0F, 5.0F}};
    requireNear(real::render::viewFromWorld(camera) * glm::vec4{0.0F, 0.0F, 0.0F, 1.0F},
                glm::vec4{0.0F, 0.0F, -5.0F, 1.0F});
}

TEST_CASE("A turned camera looks along its rotated forward axis", "[render][camera]") {
    // A quarter turn counterclockwise about +Y turns the forward axis from -Z to -X.
    const real::render::Camera camera{.orientation =
                                          glm::angleAxis(kRightAngle, glm::vec3{0.0F, 1.0F, 0.0F})};
    requireNear(real::render::viewFromWorld(camera) * glm::vec4{-3.0F, 0.0F, 0.0F, 1.0F},
                glm::vec4{0.0F, 0.0F, -3.0F, 1.0F});
}

TEST_CASE("The view matrix is the inverse of the camera's world transform", "[render][camera]") {
    const real::render::Camera camera{
        .position = {1.0F, 2.0F, 3.0F},
        .orientation = glm::angleAxis(0.7F, glm::normalize(glm::vec3{1.0F, 1.0F, 0.0F}))};
    const glm::mat4 worldFromView =
        glm::translate(glm::mat4{1.0F}, camera.position) * glm::mat4_cast(camera.orientation);
    requireNear(real::render::viewFromWorld(camera), glm::inverse(worldFromView));
}

TEST_CASE("A point straight ahead projects to the centre", "[render][camera]") {
    const glm::vec3 ndc = toNdc({0.0F, 0.0F, -5.0F});
    requireNear(ndc.x, 0.0F);
    requireNear(ndc.y, 0.0F);
}

TEST_CASE("The field of view's edges project to the edges of NDC", "[render][camera]") {
    requireNear(toNdc({0.0F, 5.0F, -5.0F}).y, 1.0F);
    requireNear(toNdc({10.0F, 0.0F, -5.0F}).x, 1.0F);
}

TEST_CASE("The near plane projects to depth 1", "[render][camera]") {
    requireNear(toNdc({0.0F, 0.0F, -kNear}).z, 1.0F);
}

TEST_CASE("Depth decreases with distance and stays above 0", "[render][camera]") {
    // Reversed-Z: with no far plane, depth is near / distance.
    requireNear(toNdc({0.0F, 0.0F, -1.0F}).z, kNear);
    float previous = 1.0F;
    for (const float distance : {0.2F, 1.0F, 10.0F, 1.0e3F, 1.0e6F}) {
        const float depth = toNdc({0.0F, 0.0F, -distance}).z;
        CHECK(depth < previous);
        CHECK(depth > 0.0F);
        previous = depth;
    }
}

TEST_CASE("A point nearer than the near plane is clipped", "[render][camera]") {
    // Direct3D clips a point whose clip-space z exceeds its w, that is whose depth exceeds 1.
    const glm::vec4 clip = toClip({0.0F, 0.0F, -kNear / 2.0F});
    CHECK(clip.w > 0.0F);
    CHECK(clip.z > clip.w);
}

TEST_CASE("A point behind the camera gets a negative w", "[render][camera]") {
    CHECK(toClip({0.0F, 0.0F, 1.0F}).w < 0.0F);
}

TEST_CASE("An exposure of EV100 0 lets 1 / 1.2 of the light through", "[render][camera]") {
    requireNear(real::render::exposureMultiplier({.ev100 = 0.0F}), 1.0F / 1.2F);
}

TEST_CASE("Each EV100 step up halves the light the camera lets through", "[render][camera]") {
    for (const float ev100 : {-3.0F, 0.0F, 7.5F, 15.0F}) {
        CAPTURE(ev100);
        const float multiplier = real::render::exposureMultiplier({.ev100 = ev100});
        const float stoppedDown = real::render::exposureMultiplier({.ev100 = ev100 + 1.0F});
        REQUIRE_THAT(static_cast<double>(stoppedDown / multiplier),
                     Catch::Matchers::WithinRel(0.5, 1e-6));
    }
}

TEST_CASE("An EV100 of -log2(1.2) lets all of the light through", "[render][camera]") {
    requireNear(real::render::exposureMultiplier({.ev100 = -std::log2(1.2F)}), 1.0F);
}

TEST_CASE("A default camera is exposed for a sunny day", "[render][camera]") {
    CHECK(real::render::Camera{}.ev100 == 15.0F);
}
