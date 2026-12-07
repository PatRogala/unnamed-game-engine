#include "real/render/camera.hpp"
#include "real/render/shadow_fitting.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/quaternion_trigonometric.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cmath>
#include <numbers>

// Fitting the directional light's shadow map to the camera's view
// (docs/adr/0028-directional-light-shadows.md), checked without a GPU.

namespace {

constexpr float kAspect = 16.0F / 9.0F;
constexpr float kShadowDistance = 50.0F;
constexpr int kMapSize = 2048;

// A camera somewhere off the origin, looking down and to the side, so that no axis lines up.
real::render::Camera tiltedCamera() {
    const glm::quat yaw = glm::angleAxis(0.6F, glm::vec3{0.0F, 1.0F, 0.0F});
    const glm::quat pitch = glm::angleAxis(-0.4F, glm::vec3{1.0F, 0.0F, 0.0F});
    return {.position = {3.0F, 2.0F, -7.0F}, .orientation = yaw * pitch};
}

// A sun in the afternoon: from high up, in front of and to the right of tiltedCamera().
const glm::vec3 kAfternoonSun = glm::normalize(glm::vec3{-0.4F, -1.0F, 0.3F});

// The eight corners of the camera's view between its near plane and the given distance, in world
// space, worked out from the camera's description rather than its matrices.
std::array<glm::vec3, 8> viewCorners(const real::render::Camera& camera, float aspectRatio,
                                     float distance) {
    const float halfHeight = std::tan(camera.verticalFieldOfView / 2.0F);
    const float halfWidth = halfHeight * aspectRatio;
    std::array<glm::vec3, 8> corners{};
    std::size_t index = 0;
    for (const float depth : {camera.nearPlane, distance}) {
        for (const float x : {-1.0F, 1.0F}) {
            for (const float y : {-1.0F, 1.0F}) {
                const glm::vec3 inView{x * halfWidth * depth, y * halfHeight * depth, -depth};
                corners.at(index) = camera.position + (camera.orientation * inView);
                ++index;
            }
        }
    }
    return corners;
}

// Where a world-space point lands in the shadow map, in texels from its centre.
glm::vec2 texelsOf(const glm::mat4& shadowClipFromWorld, glm::vec3 world) {
    const glm::vec4 clip = shadowClipFromWorld * glm::vec4{world, 1.0F};
    return glm::vec2{clip} * (static_cast<float>(kMapSize) / 2.0F);
}

bool isWhole(float value) {
    return std::abs(value - std::round(value)) < 1e-2F;
}

} // namespace

TEST_CASE("The view's bounding sphere holds every corner of the view up to the shadow distance",
          "[render][shadows]") {
    const auto [fieldOfView, aspectRatio, distance] = GENERATE(table<float, float, float>({
        {std::numbers::pi_v<float> / 3.0F, kAspect, kShadowDistance},
        {std::numbers::pi_v<float> / 2.0F, 1.0F, 5.0F},
        // Narrow, so that the far corners alone decide the sphere.
        {0.1F, 0.5F, 200.0F},
        // Wide and short, so that the near corners matter too.
        {2.8F, 3.0F, 0.5F},
    }));
    CAPTURE(fieldOfView, aspectRatio, distance);
    real::render::Camera camera = tiltedCamera();
    camera.verticalFieldOfView = fieldOfView;

    const real::render::BoundingSphere sphere =
        real::render::viewBoundingSphere(camera, aspectRatio, distance);
    for (const glm::vec3& corner : viewCorners(camera, aspectRatio, distance)) {
        CAPTURE(corner.x, corner.y, corner.z);
        CHECK(glm::distance(corner, sphere.center) <= sphere.radius * (1.0F + 1e-5F));
    }
}

TEST_CASE("The view's bounding sphere is no larger than its corners need", "[render][shadows]") {
    const real::render::Camera camera = tiltedCamera();
    const real::render::BoundingSphere sphere =
        real::render::viewBoundingSphere(camera, kAspect, kShadowDistance);
    float farthest = 0.0F;
    for (const glm::vec3& corner : viewCorners(camera, kAspect, kShadowDistance)) {
        farthest = std::max(farthest, glm::distance(corner, sphere.center));
    }
    REQUIRE_THAT(static_cast<double>(farthest),
                 Catch::Matchers::WithinRel(static_cast<double>(sphere.radius), 1e-5));
}

TEST_CASE("The shadow map holds the whole view's bounding sphere", "[render][shadows]") {
    const real::render::Camera camera = tiltedCamera();
    const glm::mat4 shadowClipFromWorld = real::render::shadowClipFromWorld(
        camera, kAspect, kAfternoonSun, kShadowDistance, kMapSize);
    const real::render::BoundingSphere sphere =
        real::render::viewBoundingSphere(camera, kAspect, kShadowDistance);

    // Snapping moves the map by at most half a texel, so the sphere may reach that far past it.
    const float slack = 1.0F / static_cast<float>(kMapSize);
    for (const glm::vec3 axis :
         {glm::vec3{1.0F, 0.0F, 0.0F}, glm::vec3{0.0F, 1.0F, 0.0F}, glm::vec3{0.0F, 0.0F, 1.0F}}) {
        for (const float side : {-1.0F, 1.0F}) {
            const glm::vec4 clip = shadowClipFromWorld *
                                   glm::vec4{sphere.center + (axis * side * sphere.radius), 1.0F};
            CHECK(clip.w == 1.0F);
            CHECK(std::abs(clip.x) <= 1.0F + slack);
            CHECK(std::abs(clip.y) <= 1.0F + slack);
            CHECK(clip.z >= -1e-6F);
            CHECK(clip.z < 1.0F);
        }
    }
}

TEST_CASE("The shadow map's depth is reversed and reaches beyond the view towards the light",
          "[render][shadows]") {
    const real::render::Camera camera = tiltedCamera();
    const glm::mat4 shadowClipFromWorld = real::render::shadowClipFromWorld(
        camera, kAspect, kAfternoonSun, kShadowDistance, kMapSize);
    const real::render::BoundingSphere sphere =
        real::render::viewBoundingSphere(camera, kAspect, kShadowDistance);

    const auto depthOf = [&shadowClipFromWorld](glm::vec3 world) {
        return (shadowClipFromWorld * glm::vec4{world, 1.0F}).z;
    };
    // The far side of the sphere, as the light sees it, is at depth 0.
    REQUIRE_THAT(static_cast<double>(depthOf(sphere.center + (kAfternoonSun * sphere.radius))),
                 Catch::Matchers::WithinAbs(0.0, 1e-5));
    // Nearer the light is deeper, as with the camera's reversed-Z.
    const float nearSide = depthOf(sphere.center - (kAfternoonSun * sphere.radius));
    CHECK(nearSide > depthOf(sphere.center));
    // A caster 200 m beyond the sphere towards the light, such as a mountain outside the view,
    // still lands in the shadow map's depth range.
    const float outsideTheView =
        depthOf(sphere.center - (kAfternoonSun * (sphere.radius + 200.0F)));
    CHECK(outsideTheView > nearSide);
    CHECK(outsideTheView <= 1.0F);
}

TEST_CASE("Moving the camera by less than a texel keeps the shadow map on the same texel grid",
          "[render][shadows]") {
    const real::render::Camera camera = tiltedCamera();
    const glm::mat4 before = real::render::shadowClipFromWorld(camera, kAspect, kAfternoonSun,
                                                               kShadowDistance, kMapSize);
    const float texelSize =
        2.0F * real::render::viewBoundingSphere(camera, kAspect, kShadowDistance).radius /
        static_cast<float>(kMapSize);

    const float fraction = GENERATE(0.1F, 0.37F, 0.5F, 0.83F);
    const glm::vec3 direction = GENERATE(glm::vec3{1.0F, 0.0F, 0.0F}, glm::vec3{0.0F, 1.0F, 0.0F},
                                         glm::normalize(glm::vec3{1.0F, -2.0F, 3.0F}));
    CAPTURE(fraction, direction.x, direction.y, direction.z);
    real::render::Camera moved = camera;
    moved.position += direction * (fraction * texelSize);
    const glm::mat4 after =
        real::render::shadowClipFromWorld(moved, kAspect, kAfternoonSun, kShadowDistance, kMapSize);

    // Any fixed point in the world moves across the shadow map by a whole number of texels, or not
    // at all.
    for (const glm::vec3 point :
         {camera.position, glm::vec3{0.0F}, glm::vec3{-4.0F, 0.5F, -20.0F}}) {
        const glm::vec2 offset = texelsOf(after, point) - texelsOf(before, point);
        CAPTURE(point.x, point.y, point.z, offset.x, offset.y);
        CHECK(isWhole(offset.x));
        CHECK(isWhole(offset.y));
    }
}

TEST_CASE("Turning the camera on the spot does not change the shadow map's size",
          "[render][shadows]") {
    const real::render::Camera camera = tiltedCamera();
    const glm::mat4 before = real::render::shadowClipFromWorld(camera, kAspect, kAfternoonSun,
                                                               kShadowDistance, kMapSize);
    const float angle = GENERATE(0.3F, 1.7F, -2.9F);
    const glm::vec3 axis = GENERATE(glm::vec3{0.0F, 1.0F, 0.0F}, glm::vec3{1.0F, 0.0F, 0.0F},
                                    glm::normalize(glm::vec3{1.0F, 1.0F, -1.0F}));
    CAPTURE(angle, axis.x, axis.y, axis.z);
    real::render::Camera turned = camera;
    turned.orientation = glm::angleAxis(angle, axis) * camera.orientation;
    const glm::mat4 after = real::render::shadowClipFromWorld(turned, kAspect, kAfternoonSun,
                                                              kShadowDistance, kMapSize);

    // The length of each axis of the light's view, in clip space per metre: the map's scale.
    for (int row = 0; row < 3; ++row) {
        const glm::vec3 beforeRow{before[0][row], before[1][row], before[2][row]};
        const glm::vec3 afterRow{after[0][row], after[1][row], after[2][row]};
        CAPTURE(row);
        REQUIRE_THAT(static_cast<double>(glm::length(afterRow)),
                     Catch::Matchers::WithinRel(static_cast<double>(glm::length(beforeRow)), 1e-5));
    }
}

TEST_CASE("A light straight down or straight up gives a finite shadow map", "[render][shadows]") {
    const glm::vec3 direction =
        GENERATE(glm::vec3{0.0F, -1.0F, 0.0F}, glm::vec3{0.0F, 1.0F, 0.0F},
                 glm::vec3{0.0F, -3.0F, 0.0F}, glm::normalize(glm::vec3{1e-4F, -1.0F, 0.0F}));
    CAPTURE(direction.x, direction.y, direction.z);
    const real::render::Camera camera = tiltedCamera();
    const glm::mat4 shadowClipFromWorld =
        real::render::shadowClipFromWorld(camera, kAspect, direction, kShadowDistance, kMapSize);

    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            CAPTURE(column, row);
            CHECK(std::isfinite(shadowClipFromWorld[column][row]));
        }
    }
    // And the view is still inside it.
    const glm::vec4 centre =
        shadowClipFromWorld *
        glm::vec4{real::render::viewBoundingSphere(camera, kAspect, kShadowDistance).center, 1.0F};
    CHECK(std::abs(centre.x) < 0.01F);
    CHECK(std::abs(centre.y) < 0.01F);
    CHECK(centre.z > 0.0F);
    CHECK(centre.z < 1.0F);
}

TEST_CASE("A shadow-map texel's size is the distance between neighbouring texels in the world",
          "[render][shadows]") {
    const real::render::Camera camera = tiltedCamera();
    const glm::mat4 shadowClipFromWorld = real::render::shadowClipFromWorld(
        camera, kAspect, kAfternoonSun, kShadowDistance, kMapSize);
    const float texelSize =
        real::render::shadowTexelSize(camera, kAspect, kShadowDistance, kMapSize);

    // Any direction across the light lies in the shadow map's plane; one texel's size along it
    // moves a point by one texel.
    const glm::vec3 across = glm::normalize(glm::cross(kAfternoonSun, glm::vec3{1.0F, 0.0F, 0.0F}));
    const glm::vec3 start = camera.position;
    const glm::vec2 moved = texelsOf(shadowClipFromWorld, start + (across * texelSize)) -
                            texelsOf(shadowClipFromWorld, start);
    CHECK_THAT(static_cast<double>(glm::length(moved)), Catch::Matchers::WithinAbs(1.0, 1e-3));
}
