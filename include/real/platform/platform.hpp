#ifndef REAL_PLATFORM_PLATFORM_HPP
#define REAL_PLATFORM_PLATFORM_HPP

#include "real/platform/error.hpp"
#include "real/platform/event.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/window.hpp"

#include <expected>
#include <filesystem>
#include <functional>
#include <vector>

// Declared, not included, for the same reason as SDL_Window in window.hpp.
union SDL_Event;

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

    // Begins mouse capture (see CONTEXT.md) for the window, which must exist. While it lasts,
    // input().mousePosition() stays where the cursor was when it began, and input().mouseDelta()
    // keeps reporting motion in the same window size units as without capture, even at the
    // window's edges. It lasts until endMouseCapture(), or until the window loses focus, after
    // which pollEvents() has ended it; input().isMouseCaptured() tells which. Beginning it again
    // while it lasts changes nothing.
    //
    //   MouseCaptureFailed  the operating system refused to capture the mouse
    [[nodiscard]] std::expected<void, Error> beginMouseCapture();

    // Ends mouse capture and puts the cursor back where it was when capture began. Does nothing
    // if the mouse is not captured.
    void endMouseCapture();

  private:
    friend struct detail::SdlAccess;

    Platform() noexcept;

    InputState m_input;
    // Sees every event pollEvents() collects; set through detail::SdlAccess.
    std::function<void(const SDL_Event&)> m_eventObserver;
    bool m_ownsSdl = false;
};

// The folder the running executable is in, absolute, such as where an application finds the files
// its build copied next to it. Unlike the working directory, it does not depend on where the
// application was started from. Needs no Platform.
//
//   ExecutableDirectoryUnknown  the operating system did not say where the executable is
[[nodiscard]] std::expected<std::filesystem::path, Error> executableDirectory();

} // namespace real::platform

#endif // REAL_PLATFORM_PLATFORM_HPP
