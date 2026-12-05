# ADR-0008: SDL3 for windowing and input, behind a platform/render boundary

- Status: Accepted
- Date: 2026-12-05

## Context

[ADR-0007](0007-direct3d-12-on-windows.md) chose Direct3D 12, which needs only a native window
handle (`HWND`) to present to. Something has to create that window, pump its events, and read
keyboard, mouse, and gamepad input, including high-DPI scaling and text input.

The options considered:

1. **SDL3** (3.4 at the time of writing, zlib license, in vcpkg). Window, events, high-DPI,
   keyboard and mouse, gamepads with a large controller database, and IME text input. Large, but
   most of it would be used.
2. **GLFW.** Smaller, but gamepad and text-input support are basic; it is shaped around OpenGL
   demos.
3. **Raw Win32 with Raw Input and GameInput.** No dependency, but it re-implements a solved
   problem, including DPI awareness and controller mapping.

## Decision

- **SDL3** creates the window and provides events and input. Its GPU API and 2D renderer are not
  used.
- SDL3 lives only in the **`platform`** subsystem; D3D12 lives only in the **`render`**
  subsystem. Neither includes the other's headers.
- The **renderer** is created from the window's native handle and its **pixel size**, never its
  window size. It owns the swap chain, because the swap chain's buffers are D3D12 resources tied
  to the device's lifetime.
- The renderer does not listen to window events. Whoever runs the main loop (for now, the
  example application) is the only code that knows both subsystems, and it passes resizes to the
  renderer.
- There is no abstract `Window` interface for the renderer to query: with one implementation it
  would add indirection without a boundary.

## Consequences

- `HWND` appears in the renderer's construction parameters and nowhere else outside the
  `platform` subsystem's implementation.
- Replacing SDL3 later touches the `platform` subsystem and the main loop, not the renderer.
- SDL3 also offers audio. Whether to use it is a separate decision when audio is needed;
  miniaudio remains a candidate.
