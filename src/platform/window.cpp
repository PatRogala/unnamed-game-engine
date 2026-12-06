#include "real/platform/window.hpp"

#include "real/assert.hpp"

#include <SDL3/SDL.h>

namespace real::platform {

void Window::Deleter::operator()(SDL_Window* window) const noexcept {
    SDL_DestroyWindow(window);
}

Window::Window(SDL_Window* window) noexcept : m_window(window) {}

glm::ivec2 Window::windowSize() const {
    REAL_ASSERT(m_window != nullptr, "windowSize on a moved-from window");
    glm::ivec2 size{0, 0};
    [[maybe_unused]] const bool succeeded = SDL_GetWindowSize(m_window.get(), &size.x, &size.y);
    REAL_ASSERT(succeeded, "SDL_GetWindowSize only fails for an invalid window");
    return size;
}

glm::ivec2 Window::pixelSize() const {
    REAL_ASSERT(m_window != nullptr, "pixelSize on a moved-from window");
    glm::ivec2 size{0, 0};
    [[maybe_unused]] const bool succeeded =
        SDL_GetWindowSizeInPixels(m_window.get(), &size.x, &size.y);
    REAL_ASSERT(succeeded, "SDL_GetWindowSizeInPixels only fails for an invalid window");
    return size;
}

void* Window::nativeHandle() const {
    REAL_ASSERT(m_window != nullptr, "nativeHandle on a moved-from window");
    return SDL_GetPointerProperty(SDL_GetWindowProperties(m_window.get()),
                                  SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
}

} // namespace real::platform
