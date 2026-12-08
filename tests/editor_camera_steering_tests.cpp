#include "real/editor/camera_steering.hpp"
#include "real/editor/editor_camera.hpp"
#include "real/editor/input_ownership.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/key.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <chrono>

// arbitrateInput(platform::Platform&, CameraDrag&) needs a platform and a tool UI; the rules it
// applies are tested in editor_input_ownership_tests.cpp.

using namespace std::chrono_literals;
using real::editor::CameraDrag;
using real::editor::EditorCamera;
using real::platform::InputState;
using real::platform::Key;

namespace {

constexpr int kWindowHeight = 720;

// A frame in which the mouse moved by delta and the wheel turned by wheel notches.
InputState movedInput(glm::vec2 delta, float wheel) {
    InputState input;
    input.beginFrame();
    input.mouseMoved({100.0F, 100.0F}, delta);
    input.wheelMoved(wheel);
    return input;
}

bool sameView(const EditorCamera& actual, const EditorCamera& expected) {
    return actual.camera().position == expected.camera().position &&
           actual.yaw() == expected.yaw() && actual.pitch() == expected.pitch() &&
           actual.speed() == expected.speed() && actual.pivotDistance() == expected.pivotDistance();
}

} // namespace

TEST_CASE("The fly camera's keys, mouse and wheel steer only while flying",
          "[editor][camera_steering]") {
    InputState input = movedInput({3.0F, -2.0F}, 1.0F);
    for (const Key key : {Key::W, Key::D, Key::Q, Key::LeftShift}) {
        input.keyDown(key);
    }

    const real::editor::FlyCameraInput flying =
        real::editor::flyCameraInput(input, CameraDrag::Fly);
    CHECK(flying.move == glm::vec3{1.0F, -1.0F, 1.0F});
    CHECK(flying.look == glm::vec2{3.0F, -2.0F});
    CHECK(flying.speedSteps == 1.0F);
    CHECK(flying.fast);

    for (const CameraDrag drag : {CameraDrag::None, CameraDrag::Orbit, CameraDrag::Pan}) {
        const real::editor::FlyCameraInput other = real::editor::flyCameraInput(input, drag);
        CHECK(other.move == glm::vec3{0.0F, 0.0F, 0.0F});
        CHECK(other.look == glm::vec2{0.0F, 0.0F});
        CHECK(other.speedSteps == 0.0F);
        CHECK_FALSE(other.fast);
    }
}

TEST_CASE("Opposite fly keys held together cancel out", "[editor][camera_steering]") {
    InputState input;
    input.beginFrame();
    for (const Key key : {Key::W, Key::S, Key::A, Key::D, Key::E, Key::Q, Key::RightShift}) {
        input.keyDown(key);
    }

    const real::editor::FlyCameraInput flying =
        real::editor::flyCameraInput(input, CameraDrag::Fly);
    CHECK(flying.move == glm::vec3{0.0F, 0.0F, 0.0F});
    CHECK(flying.fast);
}

TEST_CASE("Steering orbits, pans or dollies the camera as the drag and the wheel say",
          "[editor][camera_steering]") {
    const glm::vec2 delta{12.0F, -5.0F};
    const InputState input = movedInput(delta, 2.0F);
    EditorCamera steered;
    EditorCamera expected;

    SECTION("An orbit turns about the pivot by the mouse") {
        real::editor::steerCamera(steered, input, CameraDrag::Orbit, false, kWindowHeight, 16ms);
        expected.orbit(delta);
    }
    SECTION("A pan slides the camera by the mouse") {
        real::editor::steerCamera(steered, input, CameraDrag::Pan, false, kWindowHeight, 16ms);
        expected.pan(delta, static_cast<float>(kWindowHeight));
    }
    SECTION("A minimized window, with no height, does not pan") {
        real::editor::steerCamera(steered, input, CameraDrag::Pan, false, 0, 16ms);
    }
    SECTION("The wheel dollies when it is allowed to") {
        real::editor::steerCamera(steered, input, CameraDrag::None, true, kWindowHeight, 16ms);
        expected.dolly(2.0F);
    }
    SECTION("The wheel does nothing when it is not allowed to dolly") {
        real::editor::steerCamera(steered, input, CameraDrag::None, false, kWindowHeight, 16ms);
    }
    SECTION("Flying turns by the mouse and changes the speed by the wheel") {
        real::editor::steerCamera(steered, input, CameraDrag::Fly, false, kWindowHeight, 16ms);
        expected.update({.look = delta, .speedSteps = 2.0F}, 16ms);
    }

    CHECK(sameView(steered, expected));
}
