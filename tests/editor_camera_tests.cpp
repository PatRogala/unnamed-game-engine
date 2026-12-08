#include "real/editor/editor_camera.hpp"
#include "real/render/camera.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/quaternion_trigonometric.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <numbers>

// Invalid arguments are assertion failures, which end the process, so they are not tested here.

using namespace std::chrono_literals;
using real::editor::EditorCamera;
using real::editor::FlyCameraInput;

namespace {

constexpr double kTolerance = 1e-4;
constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kQuarterTurn = kPi / 2.0F;
constexpr glm::vec3 kWorldUp{0.0F, 1.0F, 0.0F};

// Shorter than EditorCamera::kMaxFrameTime, so movement over it is not cut.
constexpr std::chrono::milliseconds kFrame{50};
constexpr float kFrameSeconds = 0.05F;

void requireNear(float actual, float expected) {
    REQUIRE_THAT(static_cast<double>(actual),
                 Catch::Matchers::WithinAbs(static_cast<double>(expected), kTolerance));
}

void requireNear(const glm::vec3& actual, const glm::vec3& expected) {
    requireNear(actual.x, expected.x);
    requireNear(actual.y, expected.y);
    requireNear(actual.z, expected.z);
}

glm::vec3 forwardOf(const real::render::Camera& camera) {
    return camera.orientation * glm::vec3{0.0F, 0.0F, -1.0F};
}

glm::vec3 rightOf(const real::render::Camera& camera) {
    return camera.orientation * glm::vec3{1.0F, 0.0F, 0.0F};
}

glm::vec3 upOf(const real::render::Camera& camera) {
    return camera.orientation * kWorldUp;
}

// A camera turned by yaw about world +Y, then pitched by pitch about its own right axis.
real::render::Camera cameraLooking(float yaw, float pitch) {
    return {.orientation =
                glm::angleAxis(yaw, kWorldUp) * glm::angleAxis(pitch, glm::vec3{1.0F, 0.0F, 0.0F})};
}

// Where point appears in a window windowSize big, in window size units from its top-left corner,
// as the renderer would draw it from camera.
glm::vec2 windowPositionOf(const real::render::Camera& camera, const glm::vec3& point,
                           const glm::vec2& windowSize) {
    const glm::vec4 clip = real::render::clipFromView(camera, windowSize.x / windowSize.y) *
                           real::render::viewFromWorld(camera) * glm::vec4{point, 1.0F};
    const glm::vec2 ndc = glm::vec2{clip} / clip.w;
    // NDC +y is up the view, while the window's +y is down.
    return {(ndc.x + 1.0F) * 0.5F * windowSize.x, (1.0F - ndc.y) * 0.5F * windowSize.y};
}

glm::vec3 positionAfterMoving(EditorCamera editorCamera, const glm::vec3& move) {
    editorCamera.update({.move = move}, kFrame);
    return editorCamera.camera().position;
}

} // namespace

TEST_CASE("A default editor camera starts like a default camera", "[editor][editor_camera]") {
    const EditorCamera editorCamera;
    const real::render::Camera expected;
    requireNear(editorCamera.camera().position, expected.position);
    requireNear(forwardOf(editorCamera.camera()), forwardOf(expected));
    requireNear(upOf(editorCamera.camera()), upOf(expected));
    CHECK(editorCamera.camera().verticalFieldOfView == expected.verticalFieldOfView);
    CHECK(editorCamera.camera().nearPlane == expected.nearPlane);
    CHECK(editorCamera.speed() == EditorCamera::kDefaultSpeed);
    CHECK(editorCamera.sensitivity() == EditorCamera::kDefaultSensitivity);
    CHECK(editorCamera.pivotDistance() == EditorCamera::kDefaultPivotDistance);
    requireNear(editorCamera.pivot(), glm::vec3{0.0F, 0.0F, -EditorCamera::kDefaultPivotDistance});
}

TEST_CASE("Moving follows the camera's yaw and pitch", "[editor][editor_camera]") {
    // Turned a quarter left, so it faces -X, and pitched 30 degrees up.
    const float pitch = kPi / 6.0F;
    const EditorCamera editorCamera{cameraLooking(kQuarterTurn, pitch)};
    const float distance = EditorCamera::kDefaultSpeed * kFrameSeconds;

    SECTION("forward goes where the camera looks, up and down included") {
        requireNear(positionAfterMoving(editorCamera, {0.0F, 0.0F, 1.0F}),
                    distance * glm::vec3{-std::cos(pitch), std::sin(pitch), 0.0F});
    }
    SECTION("right stays horizontal") {
        requireNear(positionAfterMoving(editorCamera, {1.0F, 0.0F, 0.0F}),
                    distance * glm::vec3{0.0F, 0.0F, -1.0F});
    }
    SECTION("up goes along world +Y, whatever the pitch") {
        requireNear(positionAfterMoving(editorCamera, {0.0F, 1.0F, 0.0F}), distance * kWorldUp);
    }
    SECTION("negative components move the other way") {
        requireNear(positionAfterMoving(editorCamera, {-1.0F, 0.0F, 0.0F}),
                    distance * glm::vec3{0.0F, 0.0F, 1.0F});
    }
}

TEST_CASE("Moving diagonally is no faster than moving straight", "[editor][editor_camera]") {
    const glm::vec3 position = positionAfterMoving(EditorCamera{}, {1.0F, 0.0F, 1.0F});
    requireNear(glm::length(position), EditorCamera::kDefaultSpeed * kFrameSeconds);
}

TEST_CASE("A partial move moves part of the way", "[editor][editor_camera]") {
    requireNear(positionAfterMoving(EditorCamera{}, {0.0F, 0.0F, 0.5F}),
                glm::vec3{0.0F, 0.0F, -0.5F * EditorCamera::kDefaultSpeed * kFrameSeconds});
}

TEST_CASE("Mouse look turns the way the mouse moves", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    const float lookUnits = 100.0F;
    const float angle = lookUnits * EditorCamera::kDefaultSensitivity;

    SECTION("moving the mouse right turns right") {
        editorCamera.update({.look = {lookUnits, 0.0F}}, kFrame);
        requireNear(editorCamera.yaw(), -angle);
        CHECK(forwardOf(editorCamera.camera()).x > 0.0F);
    }
    SECTION("moving the mouse up looks up") {
        editorCamera.update({.look = {0.0F, -lookUnits}}, kFrame);
        requireNear(editorCamera.pitch(), angle);
        CHECK(forwardOf(editorCamera.camera()).y > 0.0F);
    }
}

TEST_CASE("Mouse look does not depend on the frame time", "[editor][editor_camera]") {
    EditorCamera still;
    EditorCamera slow;
    const FlyCameraInput input{.look = {40.0F, -30.0F}};
    still.update(input, 0ns);
    slow.update(input, 2s);
    requireNear(still.yaw(), slow.yaw());
    requireNear(still.pitch(), slow.pitch());
    requireNear(still.yaw(), -40.0F * EditorCamera::kDefaultSensitivity);
}

TEST_CASE("Pitch stops short of straight up and straight down", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    editorCamera.update({.look = {0.0F, -1.0e6F}}, kFrame);
    CHECK(editorCamera.pitch() == EditorCamera::kMaxPitch);
    editorCamera.update({.look = {0.0F, 2.0e6F}}, kFrame);
    CHECK(editorCamera.pitch() == -EditorCamera::kMaxPitch);
}

TEST_CASE("Yaw wraps around", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    // Two and a quarter turns to the left end up a quarter turn to the left.
    const float lookUnits = -2.25F * 2.0F * kPi / EditorCamera::kDefaultSensitivity;
    editorCamera.update({.look = {lookUnits, 0.0F}}, kFrame);
    CHECK(editorCamera.yaw() >= -kPi);
    CHECK(editorCamera.yaw() <= kPi);
    requireNear(forwardOf(editorCamera.camera()), glm::vec3{-1.0F, 0.0F, 0.0F});
}

TEST_CASE("The camera never rolls", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    const std::array looks{glm::vec2{137.0F, -52.0F}, glm::vec2{-910.0F, 333.0F},
                           glm::vec2{48.0F, 1.0e4F},  glm::vec2{-2.0e4F, -7.0F},
                           glm::vec2{5.5F, -6.0e3F},  glm::vec2{612.0F, 612.0F}};
    for (const glm::vec2 look : looks) {
        editorCamera.update({.look = look}, kFrame);
        // With no roll the right axis stays horizontal and the up axis never points down.
        requireNear(rightOf(editorCamera.camera()).y, 0.0F);
        CHECK(upOf(editorCamera.camera()).y > 0.0F);
    }
}

TEST_CASE("Wheel steps multiply the speed", "[editor][editor_camera]") {
    EditorCamera editorCamera;

    SECTION("one step up multiplies it by 1.25") {
        editorCamera.update({.speedSteps = 1.0F}, kFrame);
        requireNear(editorCamera.speed(), 6.25F);
    }
    SECTION("one step down divides it by 1.25") {
        editorCamera.update({.speedSteps = -1.0F}, kFrame);
        requireNear(editorCamera.speed(), 4.0F);
    }
    SECTION("steps add up across frames") {
        editorCamera.update({.speedSteps = 1.0F}, kFrame);
        editorCamera.update({.speedSteps = 1.0F}, kFrame);
        requireNear(editorCamera.speed(), 7.8125F);
    }
    SECTION("the new speed applies to the same frame's movement") {
        editorCamera.update({.move = {0.0F, 0.0F, 1.0F}, .speedSteps = -1.0F}, kFrame);
        requireNear(editorCamera.camera().position, glm::vec3{0.0F, 0.0F, -4.0F * kFrameSeconds});
    }
}

TEST_CASE("The speed stays within its limits", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    editorCamera.update({.speedSteps = 100.0F}, kFrame);
    CHECK(editorCamera.speed() == EditorCamera::kMaxSpeed);
    editorCamera.update({.speedSteps = -100.0F}, kFrame);
    CHECK(editorCamera.speed() == EditorCamera::kMinSpeed);
}

TEST_CASE("Fast movement is four times as fast and keeps the speed", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    editorCamera.update({.move = {0.0F, 0.0F, 1.0F}, .fast = true}, kFrame);
    requireNear(editorCamera.camera().position,
                glm::vec3{0.0F, 0.0F, -4.0F * EditorCamera::kDefaultSpeed * kFrameSeconds});
    CHECK(editorCamera.speed() == EditorCamera::kDefaultSpeed);
}

TEST_CASE("A long frame moves no further than the longest frame time", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    editorCamera.update({.move = {0.0F, 0.0F, 1.0F}}, 10s);
    requireNear(editorCamera.camera().position,
                glm::vec3{0.0F, 0.0F, -EditorCamera::kDefaultSpeed * 0.1F});
}

TEST_CASE("A frame time of zero does not move the camera", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    editorCamera.update({.move = {1.0F, 1.0F, 1.0F}}, 0ns);
    requireNear(editorCamera.camera().position, glm::vec3{0.0F});
}

TEST_CASE("An editor camera takes over an existing camera", "[editor][editor_camera]") {
    SECTION("its position, lens and direction are kept") {
        real::render::Camera camera = cameraLooking(2.0F, -0.4F);
        camera.position = {1.0F, 2.0F, 3.0F};
        camera.verticalFieldOfView = 1.2F;
        camera.nearPlane = 0.25F;
        camera.ev100 = 9.5F;
        const EditorCamera editorCamera{camera};
        requireNear(editorCamera.yaw(), 2.0F);
        requireNear(editorCamera.pitch(), -0.4F);
        requireNear(editorCamera.camera().position, camera.position);
        requireNear(forwardOf(editorCamera.camera()), forwardOf(camera));
        requireNear(upOf(editorCamera.camera()), upOf(camera));
        CHECK(editorCamera.camera().verticalFieldOfView == camera.verticalFieldOfView);
        CHECK(editorCamera.camera().nearPlane == camera.nearPlane);
        CHECK(editorCamera.camera().ev100 == camera.ev100);
    }
    SECTION("a camera taken over from an editor camera gives the same editor camera") {
        EditorCamera original;
        original.update({.look = {-300.0F, -150.0F}}, kFrame);
        const EditorCamera copy{original.camera()};
        requireNear(copy.yaw(), original.yaw());
        requireNear(copy.pitch(), original.pitch());
    }
    SECTION("roll is dropped but the direction is kept") {
        real::render::Camera camera = cameraLooking(-1.0F, 0.3F);
        camera.orientation =
            camera.orientation * glm::angleAxis(0.8F, glm::vec3{0.0F, 0.0F, -1.0F});
        const EditorCamera editorCamera{camera};
        requireNear(forwardOf(editorCamera.camera()), forwardOf(camera));
        requireNear(rightOf(editorCamera.camera()).y, 0.0F);
    }
    SECTION("a camera looking straight down keeps its heading and is clamped") {
        const EditorCamera editorCamera{cameraLooking(1.0F, -kQuarterTurn)};
        requireNear(editorCamera.yaw(), 1.0F);
        CHECK(editorCamera.pitch() == -EditorCamera::kMaxPitch);
    }
}

TEST_CASE("Setting the position moves the camera there", "[editor][editor_camera]") {
    EditorCamera editorCamera{cameraLooking(0.7F, 0.2F)};
    editorCamera.setPosition({4.0F, -1.0F, 2.5F});
    requireNear(editorCamera.camera().position, glm::vec3{4.0F, -1.0F, 2.5F});
    requireNear(editorCamera.yaw(), 0.7F);
    requireNear(editorCamera.pitch(), 0.2F);
}

TEST_CASE("Setting yaw and pitch turns the camera", "[editor][editor_camera]") {
    EditorCamera editorCamera;

    SECTION("the camera looks the way they say") {
        editorCamera.setYaw(kQuarterTurn);
        editorCamera.setPitch(kPi / 6.0F);
        requireNear(editorCamera.yaw(), kQuarterTurn);
        requireNear(editorCamera.pitch(), kPi / 6.0F);
        requireNear(forwardOf(editorCamera.camera()),
                    glm::vec3{-std::cos(kPi / 6.0F), std::sin(kPi / 6.0F), 0.0F});
        requireNear(rightOf(editorCamera.camera()).y, 0.0F);
    }
    SECTION("yaw wraps around") {
        editorCamera.setYaw((2.0F * kPi) + kQuarterTurn);
        requireNear(editorCamera.yaw(), kQuarterTurn);
    }
    SECTION("pitch is clamped") {
        editorCamera.setPitch(kPi);
        CHECK(editorCamera.pitch() == EditorCamera::kMaxPitch);
        editorCamera.setPitch(-kPi);
        CHECK(editorCamera.pitch() == -EditorCamera::kMaxPitch);
    }
    SECTION("the position is kept") {
        editorCamera.setPosition({1.0F, 2.0F, 3.0F});
        editorCamera.setYaw(1.0F);
        editorCamera.setPitch(-0.5F);
        requireNear(editorCamera.camera().position, glm::vec3{1.0F, 2.0F, 3.0F});
    }
}

TEST_CASE("Setting the field of view changes only the lens", "[editor][editor_camera]") {
    EditorCamera editorCamera{cameraLooking(0.3F, -0.1F)};
    editorCamera.setVerticalFieldOfView(1.1F);
    CHECK(editorCamera.camera().verticalFieldOfView == 1.1F);
    requireNear(editorCamera.yaw(), 0.3F);
    requireNear(editorCamera.pitch(), -0.1F);
}

TEST_CASE("Setting the exposure changes only the exposure", "[editor][editor_camera]") {
    EditorCamera editorCamera{cameraLooking(0.3F, -0.1F)};
    editorCamera.setExposure(12.0F);
    CHECK(editorCamera.camera().ev100 == 12.0F);
    requireNear(editorCamera.yaw(), 0.3F);
    requireNear(editorCamera.pitch(), -0.1F);
}

TEST_CASE("Setting the speed is the same speed the wheel changes", "[editor][editor_camera]") {
    EditorCamera editorCamera;

    SECTION("the wheel steps from the speed that was set") {
        editorCamera.setSpeed(8.0F);
        CHECK(editorCamera.speed() == 8.0F);
        editorCamera.update({.speedSteps = 1.0F}, kFrame);
        requireNear(editorCamera.speed(), 10.0F);
    }
    SECTION("the speed that was set moves the camera") {
        editorCamera.setSpeed(2.0F);
        editorCamera.update({.move = {0.0F, 0.0F, 1.0F}}, kFrame);
        requireNear(editorCamera.camera().position, glm::vec3{0.0F, 0.0F, -2.0F * kFrameSeconds});
    }
    SECTION("the speed stays within its limits") {
        editorCamera.setSpeed(1000.0F);
        CHECK(editorCamera.speed() == EditorCamera::kMaxSpeed);
        editorCamera.setSpeed(0.0F);
        CHECK(editorCamera.speed() == EditorCamera::kMinSpeed);
    }
}

TEST_CASE("Setting the sensitivity changes how far the mouse turns", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    editorCamera.setSensitivity(0.01F);
    CHECK(editorCamera.sensitivity() == 0.01F);
    editorCamera.update({.look = {-10.0F, 0.0F}}, kFrame);
    requireNear(editorCamera.yaw(), 0.1F);
}

TEST_CASE("The pivot lies the pivot distance straight ahead", "[editor][editor_camera]") {
    real::render::Camera camera = cameraLooking(kQuarterTurn, kPi / 6.0F);
    camera.position = {1.0F, 2.0F, 3.0F};
    const EditorCamera editorCamera{camera, 4.0F};
    CHECK(editorCamera.pivotDistance() == 4.0F);
    requireNear(editorCamera.pivot(), camera.position + (4.0F * forwardOf(camera)));
}

TEST_CASE("The pivot distance stays within its limits", "[editor][editor_camera]") {
    SECTION("when the camera is made") {
        CHECK(EditorCamera{{}, 0.001F}.pivotDistance() == EditorCamera::kMinPivotDistance);
        CHECK(EditorCamera{{}, 1.0e6F}.pivotDistance() == EditorCamera::kMaxPivotDistance);
    }
    SECTION("when it is set") {
        EditorCamera editorCamera;
        editorCamera.setPivotDistance(0.001F);
        CHECK(editorCamera.pivotDistance() == EditorCamera::kMinPivotDistance);
        editorCamera.setPivotDistance(1.0e6F);
        CHECK(editorCamera.pivotDistance() == EditorCamera::kMaxPivotDistance);
    }
}

TEST_CASE("Setting the pivot distance moves the pivot, not the camera", "[editor][editor_camera]") {
    real::render::Camera camera = cameraLooking(0.5F, -0.2F);
    camera.position = {-3.0F, 1.0F, 2.0F};
    EditorCamera editorCamera{camera};
    editorCamera.setPivotDistance(25.0F);
    CHECK(editorCamera.pivotDistance() == 25.0F);
    requireNear(editorCamera.camera().position, camera.position);
    requireNear(editorCamera.yaw(), 0.5F);
    requireNear(editorCamera.pitch(), -0.2F);
    requireNear(editorCamera.pivot(), camera.position + (25.0F * forwardOf(camera)));
}

TEST_CASE("Flying carries the pivot along at the same distance", "[editor][editor_camera]") {
    EditorCamera editorCamera{cameraLooking(0.3F, 0.1F), 6.0F};
    editorCamera.update({.move = {1.0F, 0.5F, 0.5F}, .look = {80.0F, -20.0F}}, kFrame);
    CHECK(editorCamera.pivotDistance() == 6.0F);
    requireNear(editorCamera.pivot(),
                editorCamera.camera().position + (6.0F * forwardOf(editorCamera.camera())));
}

TEST_CASE("Orbiting keeps the pivot and the distance to it", "[editor][editor_camera]") {
    real::render::Camera camera = cameraLooking(-0.4F, -0.5F);
    camera.position = {2.0F, 7.0F, 14.0F};
    EditorCamera editorCamera{camera, 12.0F};
    const glm::vec3 pivot = editorCamera.pivot();

    const std::array looks{glm::vec2{137.0F, -52.0F}, glm::vec2{-910.0F, 333.0F},
                           glm::vec2{48.0F, 1.0e4F}, glm::vec2{-2.0e4F, -7.0F}};
    for (const glm::vec2 look : looks) {
        editorCamera.orbit(look);
        requireNear(editorCamera.pivot(), pivot);
        requireNear(glm::length(editorCamera.camera().position - pivot), 12.0F);
        CHECK(editorCamera.pivotDistance() == 12.0F);
        requireNear(rightOf(editorCamera.camera()).y, 0.0F);
    }
}

TEST_CASE("Orbiting turns the view the way looking does", "[editor][editor_camera]") {
    SECTION("with the same sensitivity and signs") {
        EditorCamera orbiting;
        EditorCamera looking;
        const glm::vec2 look{60.0F, -40.0F};
        orbiting.orbit(look);
        looking.update({.look = look}, kFrame);
        requireNear(orbiting.yaw(), looking.yaw());
        requireNear(orbiting.pitch(), looking.pitch());
    }
    SECTION("dragging right swings the camera left around the pivot") {
        EditorCamera editorCamera;
        editorCamera.orbit({100.0F, 0.0F});
        // It started at the origin with the pivot at -Z; turned right, it now stands to the left.
        CHECK(editorCamera.camera().position.x < 0.0F);
        CHECK(forwardOf(editorCamera.camera()).x > 0.0F);
    }
    SECTION("the pitch limit holds") {
        EditorCamera editorCamera;
        editorCamera.orbit({0.0F, -1.0e6F});
        CHECK(editorCamera.pitch() == EditorCamera::kMaxPitch);
        requireNear(editorCamera.pivot(),
                    glm::vec3{0.0F, 0.0F, -EditorCamera::kDefaultPivotDistance});
    }
}

TEST_CASE("Switching between flying and orbiting never makes the camera jump",
          "[editor][editor_camera]") {
    EditorCamera editorCamera{cameraLooking(1.0F, -0.3F), 8.0F};
    editorCamera.update({.move = {0.0F, 0.0F, 1.0F}, .look = {30.0F, 10.0F}}, kFrame);

    real::render::Camera before = editorCamera.camera();
    editorCamera.orbit({0.0F, 0.0F});
    requireNear(editorCamera.camera().position, before.position);
    requireNear(forwardOf(editorCamera.camera()), forwardOf(before));

    editorCamera.orbit({-200.0F, 50.0F});
    before = editorCamera.camera();
    editorCamera.update({}, kFrame);
    requireNear(editorCamera.camera().position, before.position);
    requireNear(forwardOf(editorCamera.camera()), forwardOf(before));
}

TEST_CASE("Panning moves a point at the pivot's distance exactly with the mouse",
          "[editor][editor_camera]") {
    const glm::vec2 windowSize{1280.0F, 720.0F};
    real::render::Camera camera = cameraLooking(0.7F, -0.4F);
    camera.position = {3.0F, 5.0F, 9.0F};
    camera.verticalFieldOfView = kPi / 4.0F;

    for (const float pivotDistance : {0.5F, 8.0F, 300.0F}) {
        EditorCamera editorCamera{camera, pivotDistance};
        // The pivot, and a point beside it at the same distance in front of the camera.
        const glm::vec3 offset = (0.1F * pivotDistance * rightOf(editorCamera.camera())) -
                                 (0.05F * pivotDistance * upOf(editorCamera.camera()));
        for (const glm::vec3 point : {editorCamera.pivot(), editorCamera.pivot() + offset}) {
            EditorCamera panned = editorCamera;
            const glm::vec2 before = windowPositionOf(panned.camera(), point, windowSize);
            const glm::vec2 delta{37.0F, -21.0F};
            panned.pan(delta, windowSize.y);
            const glm::vec2 after = windowPositionOf(panned.camera(), point, windowSize);
            // Window positions of hundreds of units keep less float precision than kTolerance.
            constexpr double kWindowTolerance = 1e-3;
            CHECK_THAT(static_cast<double>(after.x - before.x),
                       Catch::Matchers::WithinAbs(static_cast<double>(delta.x), kWindowTolerance));
            CHECK_THAT(static_cast<double>(after.y - before.y),
                       Catch::Matchers::WithinAbs(static_cast<double>(delta.y), kWindowTolerance));
        }
    }
}

TEST_CASE("Panning slides the camera without turning it or changing the pivot distance",
          "[editor][editor_camera]") {
    EditorCamera editorCamera{cameraLooking(-1.2F, 0.6F), 15.0F};
    const real::render::Camera before = editorCamera.camera();
    editorCamera.pan({-250.0F, 90.0F}, 600.0F);

    CHECK(editorCamera.pivotDistance() == 15.0F);
    requireNear(editorCamera.yaw(), -1.2F);
    requireNear(editorCamera.pitch(), 0.6F);
    // Only along the camera's right and up axes, never towards where it looks.
    requireNear(glm::dot(editorCamera.camera().position - before.position, forwardOf(before)),
                0.0F);
    requireNear(editorCamera.pivot(),
                editorCamera.camera().position + (15.0F * forwardOf(editorCamera.camera())));
}

TEST_CASE("Panning right moves the camera left, and panning down moves it up",
          "[editor][editor_camera]") {
    EditorCamera editorCamera;
    editorCamera.pan({10.0F, 0.0F}, 720.0F);
    CHECK(editorCamera.camera().position.x < 0.0F);
    requireNear(editorCamera.camera().position.y, 0.0F);

    editorCamera = EditorCamera{};
    editorCamera.pan({0.0F, 10.0F}, 720.0F);
    CHECK(editorCamera.camera().position.y > 0.0F);
    requireNear(editorCamera.camera().position.x, 0.0F);
}

TEST_CASE("Panning does not depend on the sensitivity", "[editor][editor_camera]") {
    EditorCamera slow;
    EditorCamera fast;
    fast.setSensitivity(EditorCamera::kDefaultSensitivity * 4.0F);
    slow.pan({50.0F, 20.0F}, 720.0F);
    fast.pan({50.0F, 20.0F}, 720.0F);
    requireNear(fast.camera().position, slow.camera().position);
}

TEST_CASE("Dollying moves the camera towards and away from a fixed pivot",
          "[editor][editor_camera]") {
    real::render::Camera camera = cameraLooking(0.4F, -0.3F);
    camera.position = {-2.0F, 6.0F, 11.0F};
    EditorCamera editorCamera{camera, 10.0F};
    const glm::vec3 pivot = editorCamera.pivot();

    SECTION("each step away from the user divides the distance by the step factor") {
        editorCamera.dolly(1.0F);
        requireNear(editorCamera.pivotDistance(), 10.0F / EditorCamera::kDollyStepFactor);
        editorCamera.dolly(2.0F);
        requireNear(editorCamera.pivotDistance(),
                    10.0F / std::pow(EditorCamera::kDollyStepFactor, 3.0F));
    }
    SECTION("each step towards the user multiplies it") {
        editorCamera.dolly(-2.0F);
        requireNear(editorCamera.pivotDistance(),
                    10.0F * EditorCamera::kDollyStepFactor * EditorCamera::kDollyStepFactor);
    }
    SECTION("the pivot and the view stay put") {
        for (const float steps : {3.0F, -1.0F, -7.5F, 0.5F}) {
            editorCamera.dolly(steps);
            requireNear(editorCamera.pivot(), pivot);
            requireNear(glm::length(editorCamera.camera().position - pivot),
                        editorCamera.pivotDistance());
            requireNear(editorCamera.yaw(), 0.4F);
            requireNear(editorCamera.pitch(), -0.3F);
        }
    }
}

TEST_CASE("Dollying stops at the pivot distance's limits", "[editor][editor_camera]") {
    EditorCamera editorCamera{cameraLooking(0.0F, 0.0F), 1.0F};
    const glm::vec3 pivot = editorCamera.pivot();

    editorCamera.dolly(100.0F);
    CHECK(editorCamera.pivotDistance() == EditorCamera::kMinPivotDistance);
    requireNear(editorCamera.pivot(), pivot);
    // Still in front of the pivot, never past it.
    CHECK(editorCamera.camera().position.z > pivot.z);

    editorCamera.dolly(-1000.0F);
    CHECK(editorCamera.pivotDistance() == EditorCamera::kMaxPivotDistance);
    requireNear(editorCamera.pivot(), pivot);
}

TEST_CASE("Framing moves the camera to look at the pivot from the pivot distance",
          "[editor][editor_camera]") {
    real::render::Camera camera = cameraLooking(0.4F, -0.3F);
    camera.position = {-2.0F, 6.0F, 11.0F};
    EditorCamera editorCamera{camera, 10.0F};
    const glm::vec3 pivot{1.0F, 2.0F, -3.0F};

    editorCamera.frame({.pivot = pivot, .pivotDistance = 4.0F});

    requireNear(editorCamera.pivot(), pivot);
    requireNear(editorCamera.pivotDistance(), 4.0F);
    requireNear(glm::length(editorCamera.camera().position - pivot), 4.0F);
    requireNear(editorCamera.yaw(), 0.4F);
    requireNear(editorCamera.pitch(), -0.3F);
}

TEST_CASE("Framing keeps the pivot distance within its limits", "[editor][editor_camera]") {
    EditorCamera editorCamera;
    const glm::vec3 pivot{0.0F, 0.0F, -1.0F};

    editorCamera.frame({.pivot = pivot, .pivotDistance = 0.0F});
    requireNear(editorCamera.pivotDistance(), EditorCamera::kMinPivotDistance);
    requireNear(editorCamera.pivot(), pivot);

    editorCamera.frame({.pivot = pivot, .pivotDistance = 1.0e6F});
    requireNear(editorCamera.pivotDistance(), EditorCamera::kMaxPivotDistance);
    requireNear(editorCamera.pivot(), pivot);
}
