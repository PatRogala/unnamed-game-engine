#ifndef REAL_PLATFORM_INPUT_STATE_HPP
#define REAL_PLATFORM_INPUT_STATE_HPP

#include "real/platform/key.hpp"

#include <glm/vec2.hpp>

#include <bitset>

namespace real::platform {

// The keyboard and mouse as of the current frame. The platform updates it once per frame while
// it collects the operating system's events; the application only reads it. See CONTEXT.md for
// what held, pressed, and released mean.
//
// The update functions take the events in the order they happened. They are public so the
// rules can be tested without a window.
class InputState {
  public:
    [[nodiscard]] bool isHeld(Key key) const;
    [[nodiscard]] bool wasPressed(Key key) const;
    [[nodiscard]] bool wasReleased(Key key) const;

    [[nodiscard]] bool isHeld(MouseButton button) const;
    [[nodiscard]] bool wasPressed(MouseButton button) const;
    [[nodiscard]] bool wasReleased(MouseButton button) const;

    // In window size units, with the origin at the top-left corner of the window. While the
    // mouse is captured it stays where the cursor was when capture began.
    [[nodiscard]] glm::vec2 mousePosition() const noexcept {
        return m_mousePosition;
    }

    // How far the mouse moved during this frame, in window size units, whether or not it is
    // captured.
    [[nodiscard]] glm::vec2 mouseDelta() const noexcept {
        return m_mouseDelta;
    }

    // See CONTEXT.md. Begun and ended through the Platform, which also ends it when the window
    // loses focus.
    [[nodiscard]] bool isMouseCaptured() const noexcept {
        return m_mouseCaptured;
    }

    // How far the vertical wheel turned during this frame. Positive is away from the user;
    // one notch of a typical wheel is 1.
    [[nodiscard]] float wheelDelta() const noexcept {
        return m_wheelDelta;
    }

    // Starts a new frame: forgets what was pressed and released and how far the mouse and
    // wheel moved. What is held stays held.
    void beginFrame() noexcept;

    void keyDown(Key key);
    void keyUp(Key key);
    void mouseButtonDown(MouseButton button);
    void mouseButtonUp(MouseButton button);
    void mouseMoved(glm::vec2 position, glm::vec2 delta) noexcept;
    void wheelMoved(float delta) noexcept;
    void mouseCaptureChanged(bool captured) noexcept;

  private:
    template <std::size_t Count>
    struct Buttons {
        std::bitset<Count> held;
        std::bitset<Count> pressed;
        std::bitset<Count> released;

        void down(std::size_t index);
        void up(std::size_t index);
        void beginFrame() noexcept;
    };

    Buttons<kKeyCount> m_keys;
    Buttons<kMouseButtonCount> m_mouseButtons;
    glm::vec2 m_mousePosition{0.0F, 0.0F};
    glm::vec2 m_mouseDelta{0.0F, 0.0F};
    float m_wheelDelta = 0.0F;
    bool m_mouseCaptured = false;
};

} // namespace real::platform

#endif // REAL_PLATFORM_INPUT_STATE_HPP
