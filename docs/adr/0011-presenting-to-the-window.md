# ADR-0011: Presenting to the window

- Status: Accepted; "vsync always on" is superseded by
  [ADR-0020](0020-turning-vsync-off.md)
- Date: 2026-12-06

## Context

[ADR-0007](0007-direct3d-12-on-windows.md) left the swap-chain settings, the back-buffer format,
the number of frames in flight and the fence scheme to the change that introduces them.
[ADR-0010](0010-graphics-device-initialization.md) left reading DRED's report to the first change
that records commands. Presenting a cleared frame settles all of them. The back-buffer format and
the colour space it implies are the hardest to change later, because every shader and every colour
the engine passes to the renderer depend on them.

## Decision

- **The renderer is created for a window and owns its swap chain.** `Renderer::create` takes the
  `platform::Window` and keeps a borrowed reference to it; the window must outlive the renderer.
  The window gives the renderer its native handle through `Window::nativeHandle()`, an opaque
  pointer, so SDL stays inside `platform` ([ADR-0009](0009-platform-api-shape.md)). There is no
  public swap-chain type, for the same one-window reason ADR-0010 gives for the device.
- **Swap chain**: flip model with discard (`DXGI_SWAP_EFFECT_FLIP_DISCARD`), three back buffers,
  vsync always on (`Present(1, 0)`; superseded: it can be turned off since
  [ADR-0020](0020-turning-vsync-off.md)), no tearing support, and DXGI's Alt+Enter fullscreen
  toggle turned off so that it cannot fight SDL's window handling.
- **Back buffers are `R8G8B8A8_UNORM` and are drawn through `R8G8B8A8_UNORM_SRGB` views.** Flip
  model does not accept sRGB swap-chain formats; an sRGB view of a UNORM buffer makes the hardware
  encode for the display. **Every colour the engine hands the renderer, including clear colours, is
  linear**, never sRGB-encoded.
- **Two frames in flight.** Each slot has its own command allocator and remembers the value it
  signalled the renderer's single fence with; the CPU waits for that value before reusing the slot.
- **The application describes a frame in one call**, `renderFrame(const FrameDesc&)`, which waits
  for the slot, records, presents, and signals. There is no begin/end pair and no access to command
  lists.
- **The renderer follows the window's pixel size itself.** Each frame it compares the window's
  pixel size with the swap chain's and resizes the buffers after waiting for the GPU. While the
  pixel size is zero, the frame is skipped without error. On Windows, SDL keeps a minimized
  window's pixel size, so a minimized window is still rendered and presented, and presenting stays
  paced to the display.
- **Device loss is a recoverable failure, recovered from by stopping.** `renderFrame` returns
  `Error::DeviceLost` after logging the removal reason and DRED's breadcrumbs and page-fault data.
  The renderer does not recreate the device.

## Considered options

- **Two back buffers.** Less memory and latency, but with vsync the GPU stalls whenever the frame
  shown and the frame queued hold both buffers.
- **Writing sRGB values by hand into a UNORM view.** Works, but every shader then has to encode
  its output, and blending would happen in the wrong space.
- **The application forwarding `WindowResized` to the renderer.** Explicit, but an application
  that forgets gets stretched or failing frames only on some machines.
- **Recreating the device after device loss.** There is no state worth keeping yet; it is added
  when there is.

## Consequences

- HDR output, a tearing (vsync-off) mode, and frame pacing through the swap chain's waitable
  object are not supported; each is a change to this decision.
- Colour constants in engine and application code are linear. A colour picked in an sRGB tool
  has to be converted before it is used.
- The `sandbox.lifecycle` test, which presents frames, keeps the `gpu` label and runs only
  locally; CI cannot show that presenting is free of validation errors.
