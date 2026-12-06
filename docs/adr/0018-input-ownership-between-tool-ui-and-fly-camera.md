# ADR-0018: Input ownership between the tool UI and the fly camera

- Status: Accepted
- Date: 2026-12-06

## Context

The tool UI ([ADR-0015](0015-dear-imgui-for-the-tool-ui.md)) and the fly camera both read the
mouse and the keyboard. ADR-0015 left deciding who gets them to a later change. Without a rule,
WASD typed into a text field also moves the camera, Escape typed there quits the application, and
a panel under the hidden cursor is hovered and clicked while the camera turns. The behaviour
wanted is that of other editors' viewports (#26):

1. Flying starts only when the right button is pressed while the tool UI does not want the mouse.
2. While flying, the fly camera owns the mouse and the keyboard; the tool UI gets neither.
3. When not flying and the tool UI wants the keyboard, the application's shortcuts are ignored,
   Escape included.

## Decision

- **A pure function decides, once a frame:** `real::editor::arbitrateInput()` in
  `real/editor/input_ownership.hpp` takes whether the fly camera was flying, the right button's
  pressed and held state, and ImGui's `WantCaptureMouse` and `WantCaptureKeyboard`, and returns
  whether the fly camera flies this frame and whether the application's shortcuts apply. It knows
  neither the platform nor ImGui, so every rule is unit-tested without a window. It lives in
  `editor` because it is about the fly camera, an editor tool.
- **The application applies the result**, after the tool UI's `beginFrame()`, which is when ImGui
  updates its wishes for the frame. Flying is mouse capture: the application begins capture when
  flying starts and ends it when flying stops, so a lost focus, which ends capture
  ([ADR-0016](0016-mouse-capture.md)), also ends flying. The application's shortcuts are read only
  after the decision.
- **Starting needs a press, not just a held button.** A right drag that began over a panel, or a
  button still held after capture was lost, does not start flying when it reaches the scene. A
  press and release between two frames, so no longer held, does not start it either.
- **While flying the tool UI is cut off with `ImGuiConfigFlags_NoMouse` and
  `ImGuiConfigFlags_NoKeyboard`.** `NoMouse` stops ImGui hovering windows, so nothing under the
  hidden cursor is hovered or clicked. `NoKeyboard` makes ImGui ignore key and text events and
  clears the keys it holds down, so a text field that has the keyboard receives nothing. The flags
  are set from mouse capture after the decision, so ImGui sees them from the next frame's
  `NewFrame()`.
- **Shortcuts are off in the frames flying starts and stops in, as well as while flying.** Keys
  pressed in those frames were pressed while the fly camera owned the keyboard. In the frame it
  stops, ImGui's `WantCaptureKeyboard` was also computed with `NoKeyboard` set, so it cannot be
  trusted to report a text field that has the keyboard.

## Consequences

- Escape does not quit while the camera is being steered; the right button has to be released
  first. A later shortcut, such as one to toggle the stats overlay, follows the same rule by
  checking the same result.
- In the frame flying starts, ImGui has already seen that frame's keys and mouse, since its wishes
  must be known before deciding. Only a key pressed in exactly that frame can reach a text field.
- The flags belong to the ImGui context, which the application already drives directly
  (ADR-0015). If a second application needs this, setting them moves into `tool_ui::Context`.

## Considered options

- **Deciding before the tool UI's `beginFrame()`,** from the previous frame's wishes. ImGui
  documents its wishes as valid after `NewFrame()`; the previous frame's could miss a panel that
  just appeared under the cursor.
- **Withholding SDL events from ImGui while flying,** in the tool UI's event observer. A key or
  button released while flying would never reach ImGui, which would then think it still down.
