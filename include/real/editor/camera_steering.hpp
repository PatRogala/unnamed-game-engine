#ifndef REAL_EDITOR_CAMERA_STEERING_HPP
#define REAL_EDITOR_CAMERA_STEERING_HPP

#include "real/editor/editor_camera.hpp"
#include "real/editor/input_ownership.hpp"

#include <chrono>

namespace real::platform {
class InputState;
class Platform;
} // namespace real::platform

namespace real::editor {

// The fly camera's controls (README.md#running-the-sandbox). They steer only while drag is
// CameraDrag::Fly; otherwise the keys, the mouse and the wheel are left to the tool UI or to the
// other drags, and nothing is asked for. D and A move right and left, E and Q up and down, W and S
// forwards and backwards, and either Shift moves fast. Keys are physical keys, so WASD stays in
// place on any keyboard layout.
[[nodiscard]] FlyCameraInput flyCameraInput(const platform::InputState& input, CameraDrag drag);

// Decides, as arbitrateInput(const InputOwnershipFacts&) does, whether a camera drag, the gizmo or
// the tool UI gets this frame's input, from platform's input state, what the tool UI wants and what
// gizmo reports. Updates drag to the camera drag that runs this frame and returns what else was
// decided: whether the application's shortcuts apply, whether the wheel dollies, whether a click
// picks and whether the gizmo gets the mouse. The right button flies, Alt with the left button
// orbits, the middle button pans and the left button without Alt picks or drags the gizmo. Every
// camera drag is mouse capture, so the mouse can turn the camera past the window's edges; since
// capture alone does not tell which drag runs, drag remembers it. If capture fails, or the window
// loses focus and the platform ends it, the drag ends and its button has to be pressed again.
// While the mouse is captured the tool UI gets neither the mouse nor the keyboard, from its next
// frame on. Call it after the tool UI's beginFrame(), which decides what the tool UI wants this
// frame.
[[nodiscard]] InputOwnership arbitrateInput(platform::Platform& platform, CameraDrag& drag,
                                            GizmoMouse gizmo);

// Steers editorCamera with this frame's input: by drag, the camera drag that runs, if any, and by
// the wheel when wheelDollies. windowHeight is the window size's height; a minimized window, with
// no height, does not pan. frameTime must not be negative.
void steerCamera(EditorCamera& editorCamera, const platform::InputState& input, CameraDrag drag,
                 bool wheelDollies, int windowHeight, std::chrono::nanoseconds frameTime);

} // namespace real::editor

#endif // REAL_EDITOR_CAMERA_STEERING_HPP
