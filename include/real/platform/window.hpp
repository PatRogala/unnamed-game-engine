#ifndef REAL_PLATFORM_WINDOW_HPP
#define REAL_PLATFORM_WINDOW_HPP

#include <glm/vec2.hpp>

#include <memory>
#include <string>

// Declared, not included, so that code using a window needs neither SDL's headers nor its
// library.
struct SDL_Window;

namespace real::platform {

namespace detail {
// Gives the engine's own subsystems that talk to SDL what they need from a window. Defined in
// src/platform/sdl_access.hpp; not part of the public API.
struct SdlAccess;
} // namespace detail

struct WindowDesc {
    std::string title;
    glm::ivec2 windowSize{1280, 720};
    bool resizable = true;
    // Opens filling the screen's work area, with the window's frame and the taskbar still shown.
    // windowSize is then the size the window returns to when it is restored.
    bool maximized = false;
    // Never shown on screen. It still has a native handle the renderer can present to, so tests
    // can render without windows appearing over whatever the user is doing.
    bool hidden = false;
};

// An operating-system window. Created by Platform::createWindow(); only one can exist at a
// time, and it must be destroyed before the platform.
class Window {
  public:
    // See CONTEXT.md for the difference between window size and pixel size.
    [[nodiscard]] glm::ivec2 windowSize() const;
    [[nodiscard]] glm::ivec2 pixelSize() const;

    // The text in the window's title bar, UTF-8, as WindowDesc::title or setTitle() last gave it.
    [[nodiscard]] std::string title() const;
    void setTitle(const std::string& title);

    // The operating system's handle for the window, an HWND on Windows, for the renderer to
    // present to. Null when the window has none, as on SDL's offscreen video driver.
    [[nodiscard]] void* nativeHandle() const;

  private:
    friend class Platform;
    friend struct detail::SdlAccess;

    struct Deleter {
        void operator()(SDL_Window* window) const noexcept;
    };

    explicit Window(SDL_Window* window) noexcept;

    std::unique_ptr<SDL_Window, Deleter> m_window;
};

} // namespace real::platform

#endif // REAL_PLATFORM_WINDOW_HPP
