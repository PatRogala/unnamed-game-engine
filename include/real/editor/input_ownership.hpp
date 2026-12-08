#ifndef REAL_EDITOR_INPUT_OWNERSHIP_HPP
#define REAL_EDITOR_INPUT_OWNERSHIP_HPP

#include <cstdint>

namespace real::editor {

// The camera drag (see CONTEXT.md) in progress, if any.
enum class CameraDrag : std::uint8_t {
    None,
    Fly,
    Orbit,
    Pan,
};

// What decides, in one frame, whether a camera drag or the tool UI gets the mouse and the
// keyboard. The application reads it from the platform's input state and the tool UI, after the
// tool UI's beginFrame(), which updates the tool UI's wishes for this frame.
struct InputOwnershipFacts {
    // The camera drag that ran at the end of the previous frame.
    CameraDrag drag = CameraDrag::None;
    // The button that starts and holds a fly was pressed or is held this frame.
    bool flyButtonPressed = false;
    bool flyButtonHeld = false;
    // The button that starts and holds an orbit was pressed or is held this frame, and the
    // modifier it must be pressed with is held.
    bool orbitButtonPressed = false;
    bool orbitButtonHeld = false;
    bool orbitModifierHeld = false;
    // The button that starts and holds a pan was pressed or is held this frame.
    bool panButtonPressed = false;
    bool panButtonHeld = false;
    // The button that picks (see "picking" in CONTEXT.md) was pressed this frame.
    bool pickButtonPressed = false;
    // The tool UI wants this frame's mouse: the cursor is over a panel, or a drag started on one
    // is still going on.
    bool toolUiWantsMouse = false;
    // The tool UI wants this frame's keyboard, such as for typing in a text field.
    bool toolUiWantsKeyboard = false;
    // The cursor is over one of the gizmo's handles (see "gizmo" in CONTEXT.md), so that a press of
    // the pick button there starts a gizmo drag.
    bool gizmoHovered = false;
    // A gizmo drag ran at the end of the previous frame.
    bool gizmoDragging = false;
};

// What the gizmo reports about the mouse at the start of a frame, for InputOwnershipFacts.
struct GizmoMouse {
    // The cursor is over one of the gizmo's handles.
    bool hovered = false;
    // A gizmo drag is running.
    bool dragging = false;
};

// Who gets the mouse and the keyboard in this frame.
struct InputOwnership {
    // The camera drag that runs this frame: it gets the mouse and the keyboard, and the tool UI
    // gets neither until it ends. Differs from InputOwnershipFacts::drag when one starts or ends
    // this frame.
    CameraDrag drag = CameraDrag::None;
    // The application's own shortcuts, Escape included, apply this frame.
    bool shortcuts = false;
    // The wheel dollies the camera this frame (see CONTEXT.md).
    bool wheelDollies = false;
    // A click in the scene picks what is drawn under the cursor this frame.
    bool picks = false;
    // The gizmo gets the mouse this frame: a gizmo drag may start, or goes on.
    bool gizmo = false;
};

// A camera drag starts only when no drag ran in the previous frame and its button is pressed, and
// still held, while the tool UI does not want the mouse, so a click or a drag that began on a
// panel stays with the panel. An orbit also needs its modifier held when its button is pressed;
// the fly and pan buttons ignore the modifier. If several buttons are pressed in the same frame,
// flying wins over orbiting and orbiting over panning. A drag ends only when its own button is no
// longer held: the modifier and the other drags' buttons make no difference while it runs. The
// application's shortcuts apply only when no drag runs, started or ended this frame, and the tool
// UI does not want the keyboard, so keys pressed during a drag or typed into a text field never
// reach them. The wheel dollies only when no drag runs, started or ended this frame, and the tool
// UI does not want the mouse: while flying it changes the fly speed, during an orbit or a pan it
// does nothing, and over a panel it scrolls the panel. A press of the pick button picks only when
// no drag runs, started or ended this frame, and the tool UI does not want the mouse, so the press
// that starts an orbit, which shares the pick button, never picks, nor does a click on a panel
// (docs/adr/0031-editing-scenes.md).
//
// A gizmo drag owns the mouse as a camera drag does, and the two never run at once. The gizmo gets
// the mouse only when no camera drag runs, started or ended this frame, and the tool UI does not
// want the mouse, unless for the gizmo itself, which tells the tool UI it wants the mouse while it
// is hovered or dragged.
// While a gizmo drag runs, and in the frame it ends, no camera drag starts, no shortcut applies,
// the wheel does not dolly and nothing is picked. A press of the pick button over the gizmo goes
// to the gizmo instead of picking; with the orbit modifier held it orbits, and the fly and pan
// buttons start their drags over the gizmo as anywhere else.
[[nodiscard]] InputOwnership arbitrateInput(const InputOwnershipFacts& facts) noexcept;

} // namespace real::editor

#endif // REAL_EDITOR_INPUT_OWNERSHIP_HPP
