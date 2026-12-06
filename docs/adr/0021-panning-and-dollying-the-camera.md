# ADR-0021: Panning and dollying the camera

- Status: Accepted
- Date: 2026-12-06

## Context

Editors let the camera **pan** and **dolly** (see `CONTEXT.md`) as well as fly and orbit (#28).
[ADR-0019](0019-orbiting-the-camera.md) chose the **pivot** for all three and said dolly would be
what changes the pivot distance; it left the rest to this change. Pan and dolly are built on
`real::editor::EditorCamera` and `CameraDrag`, which ADR-0019 introduces, so they follow #27.

## Decision

- **Pan is a third camera drag,** `CameraDrag::Pan`. It starts when the middle button is pressed
  while the tool UI does not want the mouse, with or without Alt, so both the Unreal and the Maya
  habit work. It ends only when the middle button is released. It uses mouse capture
  ([ADR-0016](0016-mouse-capture.md)) and owns the mouse and the keyboard like the other drags:
  keys and the wheel do nothing during it, and the application's shortcuts are off as
  [ADR-0018](0018-input-ownership-between-tool-ui-and-fly-camera.md) has them. If several drag
  buttons are pressed in the same frame, fly wins over orbit and orbit over pan.
- **Pan makes the scene follow the cursor.** Dragging right moves the camera left. One window size
  unit of mouse motion moves the camera `2 · d · tan(fov / 2) / windowHeight` metres along its own
  right and up axes, where `d` is the pivot distance and `windowHeight` the window size's height.
  A point at the pivot's distance therefore stays under the cursor, at any distance. The pivot
  distance does not change, so the pivot moves with the camera. `EditorCamera::pan(delta,
  windowHeight)` takes the height from the application, as `update()` takes the frame time, so the
  camera knows nothing of the platform. Pan does not use the look sensitivity.
- **Dolly moves the camera towards a fixed pivot.** Each wheel notch away from the user divides
  the pivot distance by 1.25, and each notch towards the user multiplies it by 1.25, the same
  factor as the fly speed's steps. The distance stays clamped to 0.1–1000 m, so near the pivot the
  camera stops rather than passing through it. A step in proportion to the distance is as useful
  at 1 m as at 500 m.
- **The wheel dollies only when no camera drag runs and the tool UI does not want the mouse.**
  While flying it still changes the fly speed; during an orbit or a pan it does nothing; over a
  panel it scrolls the panel. Dolly is not a drag and does not capture the mouse.
  `arbitrateInput()` gains the middle button's pressed and held state, and its result gains
  whether the wheel dollies this frame, so the rule is unit-tested with the others.

## Consequences

- Panning hides the cursor and holds it still, as flying and orbiting do; it cannot run into the
  edge of the window.
- To get closer than 0.1 m to the pivot, or past it, the camera has to fly. The camera panel's
  pivot distance field shows what dolly changed.
- `arbitrateInput()` changes shape again, and its tests and the sandbox change with it.

## Considered options

- **Pan with a visible cursor.** Closest to "grabbing" the scene, but the cursor stops at the
  window's edge, and the existing drag rules would need exceptions for it.
- **A fixed pan rate.** Simpler, but either too fast close up or too slow far away.
- **Dolly moving the camera and the pivot together.** That is only a forward step of the fly
  camera, and it would leave nothing that changes the pivot distance.
- **Dollying through the pivot,** pushing the pivot ahead at the minimum distance, as Unreal does.
  It lets the camera pass objects, but blurs what the pivot is; flying already does that job.
