#ifndef REAL_PLATFORM_EVENT_HPP
#define REAL_PLATFORM_EVENT_HPP

#include <glm/vec2.hpp>

#include <variant>

namespace real::platform {

// The user or the operating system asked the application to end, for example by closing the
// window. The platform never ends the application itself.
struct QuitRequested {};

// The window's pixel size changed. Its window size may or may not have changed with it.
struct WindowResized {
    glm::ivec2 pixelSize;
};

// Something that happened to the application or its window since the previous frame. Keyboard
// and mouse input is not reported as events; read it from the InputState.
using Event = std::variant<QuitRequested, WindowResized>;

} // namespace real::platform

#endif // REAL_PLATFORM_EVENT_HPP
