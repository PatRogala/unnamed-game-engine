#include "real/platform/input_state.hpp"

#include "real/assert.hpp"

#include <cstddef>
#include <utility>

namespace real::platform {
namespace {

std::size_t indexOf(Key key) {
    const auto index = static_cast<std::size_t>(std::to_underlying(key));
    REAL_ASSERT(index < kKeyCount, "a key's value must be below kKeyCount");
    return index;
}

std::size_t indexOf(MouseButton button) {
    const auto index = static_cast<std::size_t>(std::to_underlying(button));
    REAL_ASSERT(index < kMouseButtonCount,
                "a mouse button's value must be below kMouseButtonCount");
    return index;
}

} // namespace

template <std::size_t Count>
void InputState::Buttons<Count>::down(std::size_t index) {
    // Holding a key makes the operating system repeat its "down" event; only the first one
    // presses the key.
    if (!held.test(index)) {
        held.set(index);
        pressed.set(index);
    }
}

template <std::size_t Count>
void InputState::Buttons<Count>::up(std::size_t index) {
    if (held.test(index)) {
        held.reset(index);
        released.set(index);
    }
}

template <std::size_t Count>
void InputState::Buttons<Count>::beginFrame() noexcept {
    pressed.reset();
    released.reset();
}

bool InputState::isHeld(Key key) const {
    return m_keys.held.test(indexOf(key));
}

bool InputState::wasPressed(Key key) const {
    return m_keys.pressed.test(indexOf(key));
}

bool InputState::wasReleased(Key key) const {
    return m_keys.released.test(indexOf(key));
}

bool InputState::isHeld(MouseButton button) const {
    return m_mouseButtons.held.test(indexOf(button));
}

bool InputState::wasPressed(MouseButton button) const {
    return m_mouseButtons.pressed.test(indexOf(button));
}

bool InputState::wasReleased(MouseButton button) const {
    return m_mouseButtons.released.test(indexOf(button));
}

void InputState::beginFrame() noexcept {
    m_keys.beginFrame();
    m_mouseButtons.beginFrame();
    m_mouseDelta = {0.0F, 0.0F};
    m_wheelDelta = 0.0F;
}

void InputState::keyDown(Key key) {
    m_keys.down(indexOf(key));
}

void InputState::keyUp(Key key) {
    m_keys.up(indexOf(key));
}

void InputState::mouseButtonDown(MouseButton button) {
    m_mouseButtons.down(indexOf(button));
}

void InputState::mouseButtonUp(MouseButton button) {
    m_mouseButtons.up(indexOf(button));
}

void InputState::mouseMoved(glm::vec2 position, glm::vec2 delta) noexcept {
    if (!m_mouseCaptured) {
        m_mousePosition = position;
    }
    m_mouseDelta += delta;
}

void InputState::wheelMoved(float delta) noexcept {
    m_wheelDelta += delta;
}

void InputState::mouseCaptureChanged(bool captured) noexcept {
    m_mouseCaptured = captured;
}

} // namespace real::platform
