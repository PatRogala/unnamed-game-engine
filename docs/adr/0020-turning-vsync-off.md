# ADR-0020: Turning vsync off

- Status: Accepted
- Date: 2026-12-06
- Supersedes: "vsync always on" in the swap-chain decision of
  [ADR-0011](0011-presenting-to-the-window.md)

## Context

[ADR-0011](0011-presenting-to-the-window.md) presents with **vsync** (see `CONTEXT.md`) always on.
With vsync on, the stats overlay's frames per second and frame time follow the display's refresh
rate, so they show how fast the display is, not how fast frames could run (#37). Turning vsync off
fixes that. On a flip-model swap chain, though, "vsync off" can mean two different things, and
whether it can change while running depends on which one is chosen.

## Decision

- **Vsync off is presenting with a sync interval of 0 and no tearing:** `Present(0, 0)`. The
  renderer no longer waits for the display; in a window, the compositor shows the newest finished
  frame at each refresh and the frames in between are never shown. The swap chain is created as
  before, without `DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING`.
- **It can change on any frame.** It is a field of the frame description, `FrameDesc::vsync`, on
  by default. Only the argument to `Present` changes, so the swap chain is never recreated and the
  renderer keeps no state for it.
- **The sandbox turns it off** with `--no-vsync` at startup, and with a checkbox in a Rendering
  panel while running. It logs each change. The stats overlay shows a "vsync off" line while vsync
  is off, so a reading that is not limited by the display can be told from one that is.

## Consequences

- With vsync off, the main loop is paced only by the frames in flight: the CPU waits for the GPU
  to finish a frame before reusing its slot. `FrameReport::waitTime` still holds that wait, so CPU
  time stays meaningful.
- A minimized window is still rendered (ADR-0011), so with vsync off it runs as fast as it can
  with nothing to show. This is accepted for a mode the user turns on; skipping frames while
  minimized would help both modes and is a separate change.
- The renderer's GPU test renders with vsync off and expects no validation messages and the same
  pixels as with vsync on; `sandbox.no_vsync` runs the sandbox with `--no-vsync`. Both have the
  `gpu` label and run only locally.

## Considered options

- **Tearing**, with `DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING` and `DXGI_PRESENT_ALLOW_TEARING`. Lowest
  latency, and needed for variable-refresh displays, but it needs a feature check, the flag on
  every `ResizeBuffers`, and a fallback where it is not supported. In a composed window it often
  does not tear anyway. Measuring how fast frames run does not need it; it is a later decision,
  when there is fullscreen or a player-facing reason.
- **A startup-only option.** Switching costs nothing more at runtime, and switching live is what
  makes the two modes easy to compare.
- **`Renderer::setVsync()`**, or a starting value in `RendererDesc`. A stateful setter to document
  and test, where a per-frame field needs neither.
- **An enum of present modes** instead of a bool. Room for a tearing mode that may never come.
- **A keyboard shortcut** to toggle it. One more key for ADR-0018's arbitration to cover, for
  little gain over the checkbox.
