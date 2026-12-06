#include "real/platform/event.hpp"
#include "real/platform/key.hpp"
#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"

#include <SDL3/SDL.h>
#include <catch2/catch_test_macros.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <utility>
#include <variant>
#include <vector>

// These tests create a real platform and window, but on SDL's offscreen video driver, which
// needs no display or GPU, so they also run on CI machines.

namespace {

real::platform::Platform createOffscreenPlatform() {
    REQUIRE(SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen"));
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    return std::move(*platform);
}

void pushEvent(SDL_Event event) {
    REQUIRE(SDL_PushEvent(&event));
}

SDL_Event keyEvent(SDL_Scancode scancode, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = scancode;
    event.key.down = down;
    return event;
}

} // namespace

TEST_CASE("A window has the window size it was created with", "[platform]") {
    auto platform = createOffscreenPlatform();

    const auto window = platform.createWindow({.title = "test", .windowSize = {320, 240}});

    REQUIRE(window.has_value());
    CHECK(window->windowSize() == glm::ivec2{320, 240});
    // The offscreen driver has no display scaling, so the pixel size equals the window size.
    CHECK(window->pixelSize() == glm::ivec2{320, 240});
}

TEST_CASE("A window without an operating-system window has no native handle", "[platform]") {
    auto platform = createOffscreenPlatform();

    const auto window = platform.createWindow({.title = "test"});

    REQUIRE(window.has_value());
    CHECK(window->nativeHandle() == nullptr);
}

TEST_CASE("A key event from the operating system reaches the input state", "[platform]") {
    auto platform = createOffscreenPlatform();

    pushEvent(keyEvent(SDL_SCANCODE_W, true));
    const auto events = platform.pollEvents();

    CHECK(events.empty());
    CHECK(platform.input().wasPressed(real::platform::Key::W));
    CHECK(platform.input().isHeld(real::platform::Key::W));

    pushEvent(keyEvent(SDL_SCANCODE_W, false));
    (void)platform.pollEvents();

    CHECK(platform.input().wasReleased(real::platform::Key::W));
    CHECK_FALSE(platform.input().isHeld(real::platform::Key::W));
}

TEST_CASE("A repeated key event does not press the key again", "[platform]") {
    auto platform = createOffscreenPlatform();
    pushEvent(keyEvent(SDL_SCANCODE_A, true));
    (void)platform.pollEvents();

    SDL_Event repeat = keyEvent(SDL_SCANCODE_A, true);
    repeat.key.repeat = true;
    pushEvent(repeat);
    (void)platform.pollEvents();

    CHECK(platform.input().isHeld(real::platform::Key::A));
    CHECK_FALSE(platform.input().wasPressed(real::platform::Key::A));
}

TEST_CASE("Mouse events from the operating system reach the input state", "[platform]") {
    auto platform = createOffscreenPlatform();

    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.x = 40.0F;
    motion.motion.y = 30.0F;
    motion.motion.xrel = 4.0F;
    motion.motion.yrel = -3.0F;
    pushEvent(motion);

    SDL_Event button{};
    button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    button.button.button = SDL_BUTTON_LEFT;
    button.button.down = true;
    pushEvent(button);

    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.y = -2.0F;
    wheel.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    pushEvent(wheel);

    (void)platform.pollEvents();

    const auto& input = platform.input();
    CHECK(input.mousePosition() == glm::vec2{40.0F, 30.0F});
    CHECK(input.mouseDelta() == glm::vec2{4.0F, -3.0F});
    CHECK(input.wasPressed(real::platform::MouseButton::Left));
    CHECK(input.wheelDelta() == 2.0F);
}

TEST_CASE("A quit from the operating system becomes a quit request", "[platform]") {
    auto platform = createOffscreenPlatform();
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    pushEvent(quit);

    const auto events = platform.pollEvents();

    CHECK(std::ranges::any_of(events, [](const real::platform::Event& event) {
        return std::holds_alternative<real::platform::QuitRequested>(event);
    }));
}
