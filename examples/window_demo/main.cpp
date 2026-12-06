#include "real/log.hpp"
#include "real/platform/event.hpp"
#include "real/platform/key.hpp"
#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"

#include <array>
#include <cstdlib>
#include <string_view>
#include <variant>

namespace {

using real::platform::Key;
using real::platform::MouseButton;

struct NamedKey {
    Key key;
    std::string_view name;
};

constexpr std::array kWatchedKeys{
    NamedKey{.key = Key::W, .name = "W"},
    NamedKey{.key = Key::A, .name = "A"},
    NamedKey{.key = Key::S, .name = "S"},
    NamedKey{.key = Key::D, .name = "D"},
    NamedKey{.key = Key::Space, .name = "Space"},
    NamedKey{.key = Key::LeftShift, .name = "Left Shift"},
    NamedKey{.key = Key::Up, .name = "Up"},
    NamedKey{.key = Key::Down, .name = "Down"},
    NamedKey{.key = Key::Left, .name = "Left"},
    NamedKey{.key = Key::Right, .name = "Right"},
};

struct NamedButton {
    MouseButton button;
    std::string_view name;
};

constexpr std::array kWatchedButtons{
    NamedButton{.button = MouseButton::Left, .name = "left"},
    NamedButton{.button = MouseButton::Middle, .name = "middle"},
    NamedButton{.button = MouseButton::Right, .name = "right"},
};

void logInput(const real::platform::InputState& input) {
    for (const auto& [key, name] : kWatchedKeys) {
        if (input.wasPressed(key)) {
            REAL_LOG_INFO(Platform, "{} pressed", name);
        }
        if (input.wasReleased(key)) {
            REAL_LOG_INFO(Platform, "{} released", name);
        }
    }
    for (const auto& [button, name] : kWatchedButtons) {
        if (input.wasPressed(button)) {
            const auto position = input.mousePosition();
            REAL_LOG_INFO(Platform, "{} mouse button pressed at ({}, {})", name, position.x,
                          position.y);
        }
    }
    if (input.wheelDelta() != 0.0F) {
        REAL_LOG_INFO(Platform, "wheel moved by {}", input.wheelDelta());
    }
}

} // namespace

int main() {
    auto platform = real::platform::Platform::create();
    if (!platform) {
        REAL_LOG_CRITICAL(Platform, "could not start the platform: {}",
                          real::platform::toString(platform.error()));
        return EXIT_FAILURE;
    }

    const auto window = platform->createWindow({.title = "real-engine window demo"});
    if (!window) {
        REAL_LOG_CRITICAL(Platform, "could not create the window: {}",
                          real::platform::toString(window.error()));
        return EXIT_FAILURE;
    }
    const auto pixelSize = window->pixelSize();
    REAL_LOG_INFO(Platform, "window open, {}x{} pixels; press Escape to quit", pixelSize.x,
                  pixelSize.y);

    // Without a renderer nothing waits for the display, so this loop keeps one CPU core busy. The
    // sandbox's loop is paced by presenting with vsync.
    bool running = true;
    while (running) {
        for (const auto& event : platform->pollEvents()) {
            if (std::holds_alternative<real::platform::QuitRequested>(event)) {
                running = false;
            } else if (const auto* resized = std::get_if<real::platform::WindowResized>(&event)) {
                REAL_LOG_INFO(Platform, "window resized to {}x{} pixels", resized->pixelSize.x,
                              resized->pixelSize.y);
            }
        }

        const auto& input = platform->input();
        logInput(input);
        if (input.wasPressed(Key::Escape)) {
            running = false;
        }
    }
    return EXIT_SUCCESS;
}
