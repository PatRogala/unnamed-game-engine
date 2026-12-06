# ADR-0019: Orbiting the camera

- Status: Accepted
- Date: 2026-12-06

## Context

The fly camera turns the camera about its own position. Editors also let the camera **orbit** (see
`CONTEXT.md`) a **pivot** with Alt and the left mouse button (#27), and pan and dolly it (#28).
All three need a point the camera moves around or towards, so that point is decided here for all
three, although only orbiting is built now.

[ADR-0018](0018-input-ownership-between-tool-ui-and-fly-camera.md) gives the mouse and the keyboard
to the fly camera while it flies. Orbiting needs the same, and the two must not run at once.

## Decision

- **The pivot is a point at a stored distance straight ahead of the camera.** The camera keeps a
  pivot distance, 10 m unless the application gives another, clamped to 0.1–1000 m. Flying keeps
  the distance, so the pivot moves with the camera; the wheel still only changes the fly speed.
  Dolly (#28) will be what changes the distance.
- **One class steers the camera in every way:** `real::editor::FlyCamera` becomes
  `real::editor::EditorCamera`. It owns position, yaw, pitch and pivot distance. Flying stays in
  `update(FlyCameraInput, frameTime)`; `orbit(look)` turns yaw and pitch, then places the camera
  at the pivot distance behind the pivot. Since both share the one yaw and pitch, switching between
  them never makes the camera jump.
- **Orbit turns the same way as looking while flying**, with the same sensitivity, the same signs
  and the same pitch limit. Dragging right swings the camera left around the pivot, which turns
  its view right, as in Maya and Unreal. Keys and the wheel do nothing during an orbit.
- **An orbit starts when the left button is pressed while either Alt key is held** and the tool UI
  does not want the mouse, and it ends only when the left button is released. Releasing Alt does
  not end it. It uses mouse capture ([ADR-0016](0016-mouse-capture.md)), as flying does, so losing
  focus ends it.
- **Only one camera drag runs at a time.** `arbitrateInput()` takes and returns
  `enum class CameraDrag { None, Fly, Orbit }` instead of the `flying` flag, and its facts gain
  the left button's pressed and held state and whether Alt is held. A running drag keeps the mouse
  and the keyboard until its own button is released; the other drag's button is ignored. If both
  are pressed in the same frame, flying wins. The application's shortcuts are off while any drag
  runs and in the frames one starts or stops, as ADR-0018 has them for flying.
- **The application remembers which drag runs**, since mouse capture no longer tells fly from
  orbit. It ends the drag when capture ends.

## Consequences

- Without a picked point the pivot is often not on any object: orbiting goes around a spot in
  space. Picking the point under the cursor (a depth readback) can come later and only needs to
  set the pivot distance when an orbit starts.
- The pivot is not drawn; the camera panel shows the pivot distance and lets it be edited. A marker
  needs debug drawing, which the renderer does not have yet.
- Turning on Dear ImGui's keyboard navigation would give Alt a meaning in the tool UI too, which
  would have to be revisited.
- The rename touches the fly camera's tests, the sandbox and the camera panel.

## Considered options

- **The point under the cursor as the pivot.** Most precise, but needs a depth readback that arrives
  a frame or two late and a fallback for empty sky. Left as a later improvement on top of this.
- **The selected object as the pivot.** There is no selection yet.
- **A separate `OrbitCamera` next to `FlyCamera`.** Two classes would each hold the same yaw, pitch
  and position and would have to be kept in step.
- **Ending an orbit when Alt is released,** as Unity mostly does. One rule for both drags, ended by
  their mouse button alone, is simpler to explain and to test.
