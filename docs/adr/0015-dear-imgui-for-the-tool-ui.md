# ADR-0015: Dear ImGui for the tool UI

- Status: Accepted; who gets the input, tool UI or fly camera, decided by
  [ADR-0018](0018-input-ownership-between-tool-ui-and-fly-camera.md)
- Date: 2026-12-06

## Context

The engine needs a **tool UI** (see `CONTEXT.md`): windows and controls for the people building
with the engine, to inspect and change what is running. The first use is a panel next to the fly
camera (#18). Showing a UI needs a library or our own code to lay it out and take input, a way for
it to get the operating system's events without breaking [ADR-0009](0009-platform-api-shape.md)
(no SDL in public headers), and a way for the renderer to draw it in the frame. Each of these
choices is hard to undo once panels are built on them.

## Decision

- **Dear ImGui is the tool UI library**, through the vcpkg port `imgui` (1.93.0 at the current
  baseline) with the features `docking-experimental`, `sdl3-binding` and `dx12-binding`. Docking
  is on; multi-viewport (panels outside the operating-system window) is off. Applications call
  `ImGui::` functions directly: a wrapper would add no boundary, so `imgui::imgui` is a **PUBLIC**
  dependency of `real_engine`. The port's CMake target also links SDL3, so applications link SDL
  through it, though they still need no SDL header.
- **A `real::tool_ui` subsystem** owns the ImGui context (`tool_ui::Context`, created and
  destroyed with RAII) and runs ImGui's stock SDL3 backend. `beginFrame()` and `endFrame()` frame
  the application's `ImGui::` calls; `endFrame()` returns the draw data. The name leaves `ui` free
  for an in-game UI. Only one context can exist, since ImGui's backends live in the current
  context.
- **The platform hands raw SDL events to the tool UI through an internal hook.**
  `src/platform/sdl_access.hpp` defines `detail::SdlAccess`, which public headers only declare as a
  friend. It gives the SDL window and sets one event observer, which `pollEvents()` calls for
  every event before updating the input state as before. Deciding who gets the input (tool UI or
  fly camera) is a later change. Only `platform/*.cpp` and `tool_ui/*.cpp` talk to SDL.
- **The renderer draws the tool UI.** `FrameDesc::ui` carries ImGui's draw data, drawn after the
  drawables, before present, in the same command list, and included in `captureFrame()`.
  `RendererDesc::toolUi` starts ImGui's stock Direct3D 12 backend in `Renderer::create`, which
  then requires the tool UI context to exist; without it, a non-null `ui` is a programmer error.
  `render` depends on the ImGui library, never on `real::tool_ui`. Lifetime: platform, window,
  tool UI context, renderer; destroyed in reverse.
- **The tool UI is drawn through a non-sRGB view.** ImGui's colours are sRGB values and it blends
  them as they are. Each back buffer gets a second, `R8G8B8A8_UNORM` render-target view (the
  buffer itself is UNORM; [ADR-0011](0011-presenting-to-the-window.md)), so the UI's colours are
  the one exception to "colours are linear".
- **ImGui's textures get 64 descriptors of the shader heap**, after the per-frame vertex buffer
  views, handed out from a free list through the backend's allocation callbacks. Running out is a
  programmer error. This replaces [ADR-0013](0013-drawing-the-first-triangle.md)'s "there is no
  descriptor allocator" for this region only.
- **The tool UI follows the display scale.** SDL 3.4 on Windows makes window size equal pixel
  size and has no hint to change that; the scaling the operating system asks for comes only from
  `SDL_GetWindowDisplayScale`. Each frame the context compares it with the scale the style was
  sized for and, when it differs, rebuilds the style from the defaults with `ScaleAllSizes` and
  `FontScaleDpi`. ImGui 1.93 rasterises fonts at their scaled size, so text stays sharp.
- **No `imgui.ini`** (`io.IniFilename = nullptr`) until saving layouts is wanted.
- ImGui's backend uploads changed textures on the renderer's queue and waits for them; this only
  happens when the font atlas changes. Its draw buffers, one per frame in flight, are reused
  safely because the renderer waits for the frame in flight before the previous one.
- No D3D12 validation message is filtered in advance. If the backend ever triggers one that is its
  own fault and harmless, that one message ID is filtered with a comment and recorded here.

### The dependency, per CLAUDE.md

- **Maintenance and use:** in active development for over ten years, released every few months,
  and used by a large share of game studios and engines for their tools.
- **License:** MIT, compatible with this project.
- **Platforms and compilers:** builds with MSVC and clang-cl; ships SDL3 and Direct3D 12 backends.
- **CMake and vcpkg:** the vcpkg port builds the core and the chosen backends and exports
  `imgui::imgui`.
- **API and documentation:** a small immediate-mode API, a demo window that doubles as reference,
  and documented backends.
- **Transitive dependencies:** none beyond SDL3 and Direct3D 12, which the engine already uses.

## Considered options

- **RmlUi.** HTML/CSS-like retained UI, suited to in-game UI, but much heavier for tools and
  needs its own render interface written by us.
- **Our own UI.** Layout, text and input handling are solved problems (CLAUDE.md).
- **Translating events ourselves** into ImGui's `AddXxxEvent` calls. Keeps SDL entirely inside the
  platform, but duplicates what the stock backend already does, including text input, cursors and
  clipboard.
- **A public SDL event hook.** Simpler, but puts SDL in the engine's public API, against ADR-0009.
- **Exposing the command list** to the application to draw ImGui itself. Leaks Direct3D into the
  application and lets it break the renderer's state.
- **Drawing the UI through the sRGB view and converting ImGui's colours to linear.** Blending and
  anti-aliasing would then look wrong, as ImGui expects to blend in sRGB.
- **Scaling the platform instead** (window size in logical units, like macOS). Not possible with
  SDL 3.4 on Windows.
