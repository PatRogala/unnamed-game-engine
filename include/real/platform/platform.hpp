#ifndef REAL_PLATFORM_PLATFORM_HPP
#define REAL_PLATFORM_PLATFORM_HPP

#include "real/platform/error.hpp"
#include "real/platform/event.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/window.hpp"

#include <expected>
#include <vector>

namespace real::platform {

// The engine's connection to the operating system's windowing and input (see CONTEXT.md).
// Only one can exist at a time. Create it before any window and destroy it after every window:
//
//   auto platform = real::platform::Platform::create();
//   auto window = platform->createWindow({.title = "Demo"});
//   while (running) {
//       for (const Event& event : platform->pollEvents()) { ... }
//       if (platform->input().wasPressed(Key::Escape)) { ... }
//   }
class Platform {
  public:
    //   InitFailed  the operating system's windowing could not be started
    [[nodiscard]] static std::expected<Platform, Error> create();

    Platform(Platform&& other) noexcept;
    Platform& operator=(Platform&&) = delete;
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;
    ~Platform();

    // Only one window can exist at a time.
    //
    //   WindowCreationFailed  the operating system refused to create the window
    [[nodiscard]] std::expected<Window, Error> createWindow(const WindowDesc& desc);

    // Starts a new frame: collects everything the operating system reported since the previous
    // call, updates the input state, and returns the events in the order they happened.
    [[nodiscard]] std::vector<Event> pollEvents();

    [[nodiscard]] const InputState& input() const noexcept {
        return m_input;
    }

  private:
    Platform() noexcept;

    InputState m_input;
    bool m_ownsSdl = false;
};

} // namespace real::platform

#endif // REAL_PLATFORM_PLATFORM_HPP
