#include "real/editor/camera_steering.hpp"

#include "real/log.hpp"
#include "real/platform/error.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/key.hpp"
#include "real/platform/platform.hpp"

#include <imgui.h>

namespace real::editor {

FlyCameraInput flyCameraInput(const platform::InputState& input, CameraDrag drag) {
    using platform::Key;
    if (drag != CameraDrag::Fly) {
        return {};
    }
    const auto axis = [&input](Key positive, Key negative) {
        return (input.isHeld(positive) ? 1.0F : 0.0F) - (input.isHeld(negative) ? 1.0F : 0.0F);
    };
    return {.move = {axis(Key::D, Key::A), axis(Key::E, Key::Q), axis(Key::W, Key::S)},
            .look = input.mouseDelta(),
            .speedSteps = input.wheelDelta(),
            .fast = input.isHeld(Key::LeftShift) || input.isHeld(Key::RightShift)};
}

InputOwnership arbitrateInput(platform::Platform& platform, CameraDrag& drag, GizmoMouse gizmo) {
    using platform::Key;
    using platform::MouseButton;
    const platform::InputState& input = platform.input();
    ImGuiIO& io = ImGui::GetIO();
    const InputOwnership ownership = arbitrateInput(
        {.drag = input.isMouseCaptured() ? drag : CameraDrag::None,
         .flyButtonPressed = input.wasPressed(MouseButton::Right),
         .flyButtonHeld = input.isHeld(MouseButton::Right),
         .orbitButtonPressed = input.wasPressed(MouseButton::Left),
         .orbitButtonHeld = input.isHeld(MouseButton::Left),
         .orbitModifierHeld = input.isHeld(Key::LeftAlt) || input.isHeld(Key::RightAlt),
         .panButtonPressed = input.wasPressed(MouseButton::Middle),
         .panButtonHeld = input.isHeld(MouseButton::Middle),
         .pickButtonPressed = input.wasPressed(MouseButton::Left),
         .toolUiWantsMouse = io.WantCaptureMouse,
         .toolUiWantsKeyboard = io.WantCaptureKeyboard,
         .gizmoHovered = gizmo.hovered,
         .gizmoDragging = gizmo.dragging});

    if (ownership.drag == CameraDrag::None) {
        platform.endMouseCapture();
    } else if (!input.isMouseCaptured()) {
        if (auto captured = platform.beginMouseCapture(); !captured) {
            REAL_LOG_WARN(Editor, "could not capture the mouse: {}",
                          platform::toString(captured.error()));
        }
    }

    drag = input.isMouseCaptured() ? ownership.drag : CameraDrag::None;

    // During a drag, the tool UI neither hovers nor clicks what is under the hidden cursor, and a
    // text field that has the keyboard gets none of the keys that steer the camera. ImGui reads
    // these flags in its next NewFrame(), from the next frame on.
    constexpr ImGuiConfigFlags kNoInput = ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;
    if (input.isMouseCaptured()) {
        io.ConfigFlags |= kNoInput;
    } else {
        io.ConfigFlags &= ~kNoInput;
    }
    return ownership;
}

void steerCamera(EditorCamera& editorCamera, const platform::InputState& input, CameraDrag drag,
                 bool wheelDollies, int windowHeight, std::chrono::nanoseconds frameTime) {
    editorCamera.update(flyCameraInput(input, drag), frameTime);
    if (drag == CameraDrag::Orbit) {
        editorCamera.orbit(input.mouseDelta());
    }
    if (drag == CameraDrag::Pan && windowHeight > 0) {
        editorCamera.pan(input.mouseDelta(), static_cast<float>(windowHeight));
    }
    if (wheelDollies) {
        editorCamera.dolly(input.wheelDelta());
    }
}

} // namespace real::editor
