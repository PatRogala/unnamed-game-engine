#include "real/editor/fly_camera.hpp"
#include "real/render/camera.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/quaternion_trigonometric.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <numbers>

// Invalid arguments are assertion failures, which end the process, so they are not tested here.

using namespace std::chrono_literals;
using real::editor::FlyCamera;
using real::editor::FlyCameraInput;

namespace {

constexpr double kTolerance = 1e-4;
constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kQuarterTurn = kPi / 2.0F;
constexpr glm::vec3 kWorldUp{0.0F, 1.0F, 0.0F};

// Shorter than FlyCamera::kMaxFrameTime, so movement over it is not cut.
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

glm::vec3 positionAfterMoving(FlyCamera flyCamera, const glm::vec3& move) {
    flyCamera.update({.move = move}, kFrame);
    return flyCamera.camera().position;
}

} // namespace

TEST_CASE("A default fly camera starts like a default camera", "[editor][fly_camera]") {
    const FlyCamera flyCamera;
    const real::render::Camera expected;
    requireNear(flyCamera.camera().position, expected.position);
    requireNear(forwardOf(flyCamera.camera()), forwardOf(expected));
    requireNear(upOf(flyCamera.camera()), upOf(expected));
    CHECK(flyCamera.camera().verticalFieldOfView == expected.verticalFieldOfView);
    CHECK(flyCamera.camera().nearPlane == expected.nearPlane);
    CHECK(flyCamera.speed() == FlyCamera::kDefaultSpeed);
    CHECK(flyCamera.sensitivity() == FlyCamera::kDefaultSensitivity);
}

TEST_CASE("Moving follows the camera's yaw and pitch", "[editor][fly_camera]") {
    // Turned a quarter left, so it faces -X, and pitched 30 degrees up.
    const float pitch = kPi / 6.0F;
    const FlyCamera flyCamera{cameraLooking(kQuarterTurn, pitch)};
    const float distance = FlyCamera::kDefaultSpeed * kFrameSeconds;

    SECTION("forward goes where the camera looks, up and down included") {
        requireNear(positionAfterMoving(flyCamera, {0.0F, 0.0F, 1.0F}),
                    distance * glm::vec3{-std::cos(pitch), std::sin(pitch), 0.0F});
    }
    SECTION("right stays horizontal") {
        requireNear(positionAfterMoving(flyCamera, {1.0F, 0.0F, 0.0F}),
                    distance * glm::vec3{0.0F, 0.0F, -1.0F});
    }
    SECTION("up goes along world +Y, whatever the pitch") {
        requireNear(positionAfterMoving(flyCamera, {0.0F, 1.0F, 0.0F}), distance * kWorldUp);
    }
    SECTION("negative components move the other way") {
        requireNear(positionAfterMoving(flyCamera, {-1.0F, 0.0F, 0.0F}),
                    distance * glm::vec3{0.0F, 0.0F, 1.0F});
    }
}

TEST_CASE("Moving diagonally is no faster than moving straight", "[editor][fly_camera]") {
    const glm::vec3 position = positionAfterMoving(FlyCamera{}, {1.0F, 0.0F, 1.0F});
    requireNear(glm::length(position), FlyCamera::kDefaultSpeed * kFrameSeconds);
}

TEST_CASE("A partial move moves part of the way", "[editor][fly_camera]") {
    requireNear(positionAfterMoving(FlyCamera{}, {0.0F, 0.0F, 0.5F}),
                glm::vec3{0.0F, 0.0F, -0.5F * FlyCamera::kDefaultSpeed * kFrameSeconds});
}

TEST_CASE("Mouse look turns the way the mouse moves", "[editor][fly_camera]") {
    FlyCamera flyCamera;
    const float lookUnits = 100.0F;
    const float angle = lookUnits * FlyCamera::kDefaultSensitivity;

    SECTION("moving the mouse right turns right") {
        flyCamera.update({.look = {lookUnits, 0.0F}}, kFrame);
        requireNear(flyCamera.yaw(), -angle);
        CHECK(forwardOf(flyCamera.camera()).x > 0.0F);
    }
    SECTION("moving the mouse up looks up") {
        flyCamera.update({.look = {0.0F, -lookUnits}}, kFrame);
        requireNear(flyCamera.pitch(), angle);
        CHECK(forwardOf(flyCamera.camera()).y > 0.0F);
    }
}

TEST_CASE("Mouse look does not depend on the frame time", "[editor][fly_camera]") {
    FlyCamera still;
    FlyCamera slow;
    const FlyCameraInput input{.look = {40.0F, -30.0F}};
    still.update(input, 0ns);
    slow.update(input, 2s);
    requireNear(still.yaw(), slow.yaw());
    requireNear(still.pitch(), slow.pitch());
    requireNear(still.yaw(), -40.0F * FlyCamera::kDefaultSensitivity);
}

TEST_CASE("Pitch stops short of straight up and straight down", "[editor][fly_camera]") {
    FlyCamera flyCamera;
    flyCamera.update({.look = {0.0F, -1.0e6F}}, kFrame);
    CHECK(flyCamera.pitch() == FlyCamera::kMaxPitch);
    flyCamera.update({.look = {0.0F, 2.0e6F}}, kFrame);
    CHECK(flyCamera.pitch() == -FlyCamera::kMaxPitch);
}

TEST_CASE("Yaw wraps around", "[editor][fly_camera]") {
    FlyCamera flyCamera;
    // Two and a quarter turns to the left end up a quarter turn to the left.
    const float lookUnits = -2.25F * 2.0F * kPi / FlyCamera::kDefaultSensitivity;
    flyCamera.update({.look = {lookUnits, 0.0F}}, kFrame);
    CHECK(flyCamera.yaw() >= -kPi);
    CHECK(flyCamera.yaw() <= kPi);
    requireNear(forwardOf(flyCamera.camera()), glm::vec3{-1.0F, 0.0F, 0.0F});
}

TEST_CASE("The camera never rolls", "[editor][fly_camera]") {
    FlyCamera flyCamera;
    const std::array looks{glm::vec2{137.0F, -52.0F}, glm::vec2{-910.0F, 333.0F},
                           glm::vec2{48.0F, 1.0e4F},  glm::vec2{-2.0e4F, -7.0F},
                           glm::vec2{5.5F, -6.0e3F},  glm::vec2{612.0F, 612.0F}};
    for (const glm::vec2 look : looks) {
        flyCamera.update({.look = look}, kFrame);
        // With no roll the right axis stays horizontal and the up axis never points down.
        requireNear(rightOf(flyCamera.camera()).y, 0.0F);
        CHECK(upOf(flyCamera.camera()).y > 0.0F);
    }
}

TEST_CASE("Wheel steps multiply the speed", "[editor][fly_camera]") {
    FlyCamera flyCamera;

    SECTION("one step up multiplies it by 1.25") {
        flyCamera.update({.speedSteps = 1.0F}, kFrame);
        requireNear(flyCamera.speed(), 6.25F);
    }
    SECTION("one step down divides it by 1.25") {
        flyCamera.update({.speedSteps = -1.0F}, kFrame);
        requireNear(flyCamera.speed(), 4.0F);
    }
    SECTION("steps add up across frames") {
        flyCamera.update({.speedSteps = 1.0F}, kFrame);
        flyCamera.update({.speedSteps = 1.0F}, kFrame);
        requireNear(flyCamera.speed(), 7.8125F);
    }
    SECTION("the new speed applies to the same frame's movement") {
        flyCamera.update({.move = {0.0F, 0.0F, 1.0F}, .speedSteps = -1.0F}, kFrame);
        requireNear(flyCamera.camera().position, glm::vec3{0.0F, 0.0F, -4.0F * kFrameSeconds});
    }
}

TEST_CASE("The speed stays within its limits", "[editor][fly_camera]") {
    FlyCamera flyCamera;
    flyCamera.update({.speedSteps = 100.0F}, kFrame);
    CHECK(flyCamera.speed() == FlyCamera::kMaxSpeed);
    flyCamera.update({.speedSteps = -100.0F}, kFrame);
    CHECK(flyCamera.speed() == FlyCamera::kMinSpeed);
}

TEST_CASE("Fast movement is four times as fast and keeps the speed", "[editor][fly_camera]") {
    FlyCamera flyCamera;
    flyCamera.update({.move = {0.0F, 0.0F, 1.0F}, .fast = true}, kFrame);
    requireNear(flyCamera.camera().position,
                glm::vec3{0.0F, 0.0F, -4.0F * FlyCamera::kDefaultSpeed * kFrameSeconds});
    CHECK(flyCamera.speed() == FlyCamera::kDefaultSpeed);
}

TEST_CASE("A long frame moves no further than the longest frame time", "[editor][fly_camera]") {
    FlyCamera flyCamera;
    flyCamera.update({.move = {0.0F, 0.0F, 1.0F}}, 10s);
    requireNear(flyCamera.camera().position,
                glm::vec3{0.0F, 0.0F, -FlyCamera::kDefaultSpeed * 0.1F});
}

TEST_CASE("A frame time of zero does not move the camera", "[editor][fly_camera]") {
    FlyCamera flyCamera;
    flyCamera.update({.move = {1.0F, 1.0F, 1.0F}}, 0ns);
    requireNear(flyCamera.camera().position, glm::vec3{0.0F});
}

TEST_CASE("A fly camera takes over an existing camera", "[editor][fly_camera]") {
    SECTION("its position, lens and direction are kept") {
        real::render::Camera camera = cameraLooking(2.0F, -0.4F);
        camera.position = {1.0F, 2.0F, 3.0F};
        camera.verticalFieldOfView = 1.2F;
        camera.nearPlane = 0.25F;
        const FlyCamera flyCamera{camera};
        requireNear(flyCamera.yaw(), 2.0F);
        requireNear(flyCamera.pitch(), -0.4F);
        requireNear(flyCamera.camera().position, camera.position);
        requireNear(forwardOf(flyCamera.camera()), forwardOf(camera));
        requireNear(upOf(flyCamera.camera()), upOf(camera));
        CHECK(flyCamera.camera().verticalFieldOfView == camera.verticalFieldOfView);
        CHECK(flyCamera.camera().nearPlane == camera.nearPlane);
    }
    SECTION("a camera taken over from a fly camera gives the same fly camera") {
        FlyCamera original;
        original.update({.look = {-300.0F, -150.0F}}, kFrame);
        const FlyCamera copy{original.camera()};
        requireNear(copy.yaw(), original.yaw());
        requireNear(copy.pitch(), original.pitch());
    }
    SECTION("roll is dropped but the direction is kept") {
        real::render::Camera camera = cameraLooking(-1.0F, 0.3F);
        camera.orientation =
            camera.orientation * glm::angleAxis(0.8F, glm::vec3{0.0F, 0.0F, -1.0F});
        const FlyCamera flyCamera{camera};
        requireNear(forwardOf(flyCamera.camera()), forwardOf(camera));
        requireNear(rightOf(flyCamera.camera()).y, 0.0F);
    }
    SECTION("a camera looking straight down keeps its heading and is clamped") {
        const FlyCamera flyCamera{cameraLooking(1.0F, -kQuarterTurn)};
        requireNear(flyCamera.yaw(), 1.0F);
        CHECK(flyCamera.pitch() == -FlyCamera::kMaxPitch);
    }
}

TEST_CASE("Setting the position moves the camera there", "[editor][fly_camera]") {
    FlyCamera flyCamera{cameraLooking(0.7F, 0.2F)};
    flyCamera.setPosition({4.0F, -1.0F, 2.5F});
    requireNear(flyCamera.camera().position, glm::vec3{4.0F, -1.0F, 2.5F});
    requireNear(flyCamera.yaw(), 0.7F);
    requireNear(flyCamera.pitch(), 0.2F);
}

TEST_CASE("Setting yaw and pitch turns the camera", "[editor][fly_camera]") {
    FlyCamera flyCamera;

    SECTION("the camera looks the way they say") {
        flyCamera.setYaw(kQuarterTurn);
        flyCamera.setPitch(kPi / 6.0F);
        requireNear(flyCamera.yaw(), kQuarterTurn);
        requireNear(flyCamera.pitch(), kPi / 6.0F);
        requireNear(forwardOf(flyCamera.camera()),
                    glm::vec3{-std::cos(kPi / 6.0F), std::sin(kPi / 6.0F), 0.0F});
        requireNear(rightOf(flyCamera.camera()).y, 0.0F);
    }
    SECTION("yaw wraps around") {
        flyCamera.setYaw((2.0F * kPi) + kQuarterTurn);
        requireNear(flyCamera.yaw(), kQuarterTurn);
    }
    SECTION("pitch is clamped") {
        flyCamera.setPitch(kPi);
        CHECK(flyCamera.pitch() == FlyCamera::kMaxPitch);
        flyCamera.setPitch(-kPi);
        CHECK(flyCamera.pitch() == -FlyCamera::kMaxPitch);
    }
    SECTION("the position is kept") {
        flyCamera.setPosition({1.0F, 2.0F, 3.0F});
        flyCamera.setYaw(1.0F);
        flyCamera.setPitch(-0.5F);
        requireNear(flyCamera.camera().position, glm::vec3{1.0F, 2.0F, 3.0F});
    }
}

TEST_CASE("Setting the field of view changes only the lens", "[editor][fly_camera]") {
    FlyCamera flyCamera{cameraLooking(0.3F, -0.1F)};
    flyCamera.setVerticalFieldOfView(1.1F);
    CHECK(flyCamera.camera().verticalFieldOfView == 1.1F);
    requireNear(flyCamera.yaw(), 0.3F);
    requireNear(flyCamera.pitch(), -0.1F);
}

TEST_CASE("Setting the speed is the same speed the wheel changes", "[editor][fly_camera]") {
    FlyCamera flyCamera;

    SECTION("the wheel steps from the speed that was set") {
        flyCamera.setSpeed(8.0F);
        CHECK(flyCamera.speed() == 8.0F);
        flyCamera.update({.speedSteps = 1.0F}, kFrame);
        requireNear(flyCamera.speed(), 10.0F);
    }
    SECTION("the speed that was set moves the camera") {
        flyCamera.setSpeed(2.0F);
        flyCamera.update({.move = {0.0F, 0.0F, 1.0F}}, kFrame);
        requireNear(flyCamera.camera().position, glm::vec3{0.0F, 0.0F, -2.0F * kFrameSeconds});
    }
    SECTION("the speed stays within its limits") {
        flyCamera.setSpeed(1000.0F);
        CHECK(flyCamera.speed() == FlyCamera::kMaxSpeed);
        flyCamera.setSpeed(0.0F);
        CHECK(flyCamera.speed() == FlyCamera::kMinSpeed);
    }
}

TEST_CASE("Setting the sensitivity changes how far the mouse turns", "[editor][fly_camera]") {
    FlyCamera flyCamera;
    flyCamera.setSensitivity(0.01F);
    CHECK(flyCamera.sensitivity() == 0.01F);
    flyCamera.update({.look = {-10.0F, 0.0F}}, kFrame);
    requireNear(flyCamera.yaw(), 0.1F);
}
