#include "real/platform/input_state.hpp"
#include "real/platform/key.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/vec2.hpp>

using real::platform::InputState;
using real::platform::Key;
using real::platform::MouseButton;

TEST_CASE("A new input state has nothing held, pressed, or released", "[platform][input]") {
    const InputState input;

    CHECK_FALSE(input.isHeld(Key::Space));
    CHECK_FALSE(input.wasPressed(Key::Space));
    CHECK_FALSE(input.wasReleased(Key::Space));
    CHECK_FALSE(input.isHeld(MouseButton::Left));
    CHECK(input.mousePosition() == glm::vec2{0.0F, 0.0F});
    CHECK(input.mouseDelta() == glm::vec2{0.0F, 0.0F});
    CHECK(input.wheelDelta() == 0.0F);
}

TEST_CASE("A key that goes down is pressed for one frame and held until it goes up",
          "[platform][input]") {
    InputState input;

    input.beginFrame();
    input.keyDown(Key::W);
    CHECK(input.isHeld(Key::W));
    CHECK(input.wasPressed(Key::W));
    CHECK_FALSE(input.wasReleased(Key::W));

    input.beginFrame();
    CHECK(input.isHeld(Key::W));
    CHECK_FALSE(input.wasPressed(Key::W));

    input.beginFrame();
    input.keyUp(Key::W);
    CHECK_FALSE(input.isHeld(Key::W));
    CHECK(input.wasReleased(Key::W));
    CHECK_FALSE(input.wasPressed(Key::W));

    input.beginFrame();
    CHECK_FALSE(input.wasReleased(Key::W));
}

TEST_CASE("A key tapped between two frames is pressed and released but not held",
          "[platform][input]") {
    InputState input;

    input.beginFrame();
    input.keyDown(Key::Space);
    input.keyUp(Key::Space);

    CHECK(input.wasPressed(Key::Space));
    CHECK(input.wasReleased(Key::Space));
    CHECK_FALSE(input.isHeld(Key::Space));
}

TEST_CASE("Going down again while held does not press a key again", "[platform][input]") {
    InputState input;
    input.beginFrame();
    input.keyDown(Key::A);

    input.beginFrame();
    input.keyDown(Key::A);

    CHECK(input.isHeld(Key::A));
    CHECK_FALSE(input.wasPressed(Key::A));
}

TEST_CASE("Going up while not held does not release a key", "[platform][input]") {
    InputState input;
    input.beginFrame();
    input.keyUp(Key::A);

    CHECK_FALSE(input.wasReleased(Key::A));
}

TEST_CASE("Keys are independent of each other", "[platform][input]") {
    InputState input;
    input.beginFrame();
    input.keyDown(Key::LeftShift);

    CHECK(input.isHeld(Key::LeftShift));
    CHECK_FALSE(input.isHeld(Key::RightShift));
}

TEST_CASE("A key without a name can be queried by its value", "[platform][input]") {
    // 0x53 is Num Lock in the USB HID keyboard usage table.
    const auto numLock = static_cast<Key>(0x53);
    InputState input;
    input.beginFrame();
    input.keyDown(numLock);

    CHECK(input.isHeld(numLock));
}

TEST_CASE("Mouse buttons follow the same held, pressed, and released rules", "[platform][input]") {
    InputState input;

    input.beginFrame();
    input.mouseButtonDown(MouseButton::Right);
    CHECK(input.isHeld(MouseButton::Right));
    CHECK(input.wasPressed(MouseButton::Right));
    CHECK_FALSE(input.isHeld(MouseButton::Left));

    input.beginFrame();
    CHECK_FALSE(input.wasPressed(MouseButton::Right));
    input.mouseButtonUp(MouseButton::Right);
    CHECK(input.wasReleased(MouseButton::Right));
    CHECK_FALSE(input.isHeld(MouseButton::Right));
}

TEST_CASE("Mouse motion within a frame adds up, and the next frame starts from zero",
          "[platform][input]") {
    InputState input;

    input.beginFrame();
    input.mouseMoved({10.0F, 20.0F}, {10.0F, 20.0F});
    input.mouseMoved({13.0F, 18.0F}, {3.0F, -2.0F});
    CHECK(input.mousePosition() == glm::vec2{13.0F, 18.0F});
    CHECK(input.mouseDelta() == glm::vec2{13.0F, 18.0F});

    input.beginFrame();
    CHECK(input.mousePosition() == glm::vec2{13.0F, 18.0F});
    CHECK(input.mouseDelta() == glm::vec2{0.0F, 0.0F});
}

TEST_CASE("Wheel movement within a frame adds up, and the next frame starts from zero",
          "[platform][input]") {
    InputState input;

    input.beginFrame();
    input.wheelMoved(1.0F);
    input.wheelMoved(0.5F);
    CHECK(input.wheelDelta() == 1.5F);

    input.beginFrame();
    CHECK(input.wheelDelta() == 0.0F);
}

TEST_CASE("While the mouse is captured its position stays put and its motion still adds up",
          "[platform][input]") {
    InputState input;
    input.beginFrame();
    input.mouseMoved({100.0F, 50.0F}, {0.0F, 0.0F});

    input.mouseCaptureChanged(true);
    CHECK(input.isMouseCaptured());
    input.mouseMoved({140.0F, 20.0F}, {40.0F, -30.0F});
    input.mouseMoved({145.0F, 25.0F}, {5.0F, 5.0F});

    CHECK(input.mousePosition() == glm::vec2{100.0F, 50.0F});
    CHECK(input.mouseDelta() == glm::vec2{45.0F, -25.0F});
}

TEST_CASE("Once mouse capture ends the position follows the mouse again", "[platform][input]") {
    InputState input;
    input.beginFrame();
    input.mouseCaptureChanged(true);
    input.mouseMoved({30.0F, 30.0F}, {30.0F, 30.0F});

    input.mouseCaptureChanged(false);
    CHECK_FALSE(input.isMouseCaptured());
    input.mouseMoved({31.0F, 32.0F}, {1.0F, 2.0F});

    CHECK(input.mousePosition() == glm::vec2{31.0F, 32.0F});
    CHECK(input.mouseDelta() == glm::vec2{31.0F, 32.0F});
}

TEST_CASE("Mouse capture lasts across frames until it ends", "[platform][input]") {
    InputState input;
    CHECK_FALSE(input.isMouseCaptured());

    input.mouseCaptureChanged(true);
    input.beginFrame();

    CHECK(input.isMouseCaptured());
}
