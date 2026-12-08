# real-engine

A custom 3D game engine written in C++23. See `CLAUDE.md` for project conventions.

## Prerequisites

- Visual Studio 2022 or newer (or Build Tools) with the **Desktop development with C++**
  workload, including **C++ Clang tools for Windows** for the clang-cl presets.
  These provide MSVC, clang-cl, CMake (3.28+), and Ninja.
- Supported compilers (configure fails otherwise):
  - MSVC 19.52 or newer (Visual Studio 18).
  - clang-cl 22 or newer. The clang-cl shipped with Visual Studio is tested locally; CI's
    clang-tidy job builds with a standalone LLVM 22 install.
- Target platform: Windows x64 only, with a DirectX 12 Ultimate GPU (see
  [ADR-0007](docs/adr/0007-direct3d-12-on-windows.md)).
- [vcpkg](https://github.com/microsoft/vcpkg), with the `VCPKG_ROOT` environment variable
  pointing at it. Either a local clone or the copy bundled with Visual Studio works; note that
  the Visual Studio developer shell sets `VCPKG_ROOT` to its bundled copy.

The engine is compiled as exactly C++23 (`/std:c++23` on MSVC, `-std=c++23` on clang-cl).
`src/language_standard.cpp` fails the build if any other language mode is used.

## Dependencies

Third-party libraries are declared in `vcpkg.json` and installed automatically during configure
(vcpkg manifest mode) into `build/<preset>/vcpkg_installed/`, for the `x64-windows` triplet.

Versions are pinned by the manifest's `builtin-baseline`, a commit of the vcpkg registry, so
every machine installs the same versions regardless of which vcpkg instance it uses. To move to
newer versions, run `vcpkg x-update-baseline` in the repository root and commit the change.

Engine dependencies:

- [spdlog](https://github.com/gabime/spdlog): logging (see [Logging](#logging)), built with
  `std::format` instead of the fmt library.
- [GLM](https://github.com/g-truc/glm): vector, matrix, and quaternion types (see
  [ADR-0005](docs/adr/0005-glm-for-math.md)), configured for the engine's
  [math conventions](docs/math-conventions.md).
- [SDL3](https://github.com/libsdl-org/SDL): windows, operating-system events, and keyboard and
  mouse input, used only inside the `platform` subsystem (see
  [ADR-0008](docs/adr/0008-sdl3-for-windowing-and-input.md) and
  [ADR-0009](docs/adr/0009-platform-api-shape.md)). It is linked as `SDL3.dll`, which vcpkg copies
  next to each executable after it is built.
- [DirectX-Headers](https://github.com/microsoft/DirectX-Headers) and the
  [DirectX 12 Agility SDK](https://devblogs.microsoft.com/directx/directx12agility/): the current
  Direct3D 12 headers and runtime, used only inside the `render` subsystem (see
  [ADR-0007](docs/adr/0007-direct3d-12-on-windows.md) and
  [ADR-0010](docs/adr/0010-graphics-device-initialization.md)). An executable that creates a
  renderer calls `real_use_agility_sdk(<target>)` in CMake, which copies the runtime's DLLs into a
  `D3D12/` folder next to it.
- [DirectX Shader Compiler (DXC)](https://github.com/microsoft/DirectXShaderCompiler): compiles
  the engine's HLSL shaders in `src/render/shaders/` at build time, so a shader that does not
  compile, or compiles with a warning, fails the build. The compiled shaders are built into the
  engine library (see [ADR-0013](docs/adr/0013-drawing-the-first-triangle.md)); only the build
  uses DXC, not the running program.
- [stb](https://github.com/nothings/stb): `stb_image` decodes PNG and JPEG images and
  `stb_image_resize2` generates their mip levels, inside the `asset` subsystem only (see
  [ADR-0024](docs/adr/0024-stb-image-for-decoding-images.md)). The image tests also use
  `stb_image_write` to encode their inputs.
- [fastgltf](https://github.com/spnda/fastgltf): reads glTF 2.0 models (`.gltf` and `.glb`),
  inside the `asset` subsystem only (see
  [ADR-0023](docs/adr/0023-fastgltf-and-the-asset-subsystem.md)). It brings
  [simdjson](https://github.com/simdjson/simdjson) and [simdutf](https://github.com/simdutf/simdutf)
  with it, and is linked as `fastgltf.dll`, which vcpkg copies next to each executable.
- [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo): the editor's gizmo, which moves, rotates
  and scales the selection, drawn through Dear ImGui, inside `src/editor/gizmo.cpp` only (see
  [ADR-0031](docs/adr/0031-editing-scenes.md)). Writing our own would repeat its hit testing,
  dragging and snapping for no gain. It is linked statically.

Test-only dependencies (Catch2) live in the manifest's `tests` feature, which is installed only
when `REAL_BUILD_TESTS` is `ON`.

## Logging

Engine code logs with the macros in `include/real/log.hpp`. Each message has a **log category**,
the subsystem it comes from, and a **log level**:

```cpp
#include "real/log.hpp"

REAL_LOG_INFO(Core, "loaded {} meshes from {}", count, path.string());
```

Messages are written synchronously to stderr (colored by level) and to the debugger output
window:

```text
[14:02:31.457] [core] [info] loaded 3 meshes from assets/scene.gltf  (scene.cpp:42)
```

Each category drops messages below its minimum level: Debug in Debug builds, Info otherwise.
Change it at runtime with `real::log::setLevel(real::log::Category::Core, real::log::Level::Trace)`.
There is no setup call; a category's logger is created the first time it is used.

The reasons behind this design are in [ADR-0003](docs/adr/0003-spdlog-for-logging.md); the rules
for using it are in [`docs/conventions.md`](docs/conventions.md#logging).

## Building

The compilers and Ninja are only on `PATH` inside a Visual Studio developer environment, so run
these commands from **Developer PowerShell for VS** (Start menu), or load it into an existing
PowerShell session:

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64
```

Then configure, build, and test with a preset:

```powershell
cmake --preset msvc-debug
cmake --build --preset msvc-debug
ctest --preset msvc-debug
```

Available presets: `msvc-debug`, `msvc-release`, `clang-cl-debug`, `clang-cl-release`, and
`clang-cl-tidy` (see [Static analysis](#static-analysis)).
Build output goes to `build/<preset>/`.

### Options

| Option                    | Default | Effect                                                       |
|---------------------------|---------|--------------------------------------------------------------|
| `REAL_BUILD_TESTS`        | `ON`¹   | Build the Catch2 unit tests and install their dependencies.  |
| `REAL_BUILD_EXAMPLES`     | `ON`¹   | Build the example applications in `examples/`.               |
| `REAL_BUILD_APPS`         | `ON`¹   | Build the applications in `apps/` and their smoke tests.     |
| `REAL_WARNINGS_AS_ERRORS` | `ON`¹   | Fail the build on compiler warnings in project targets.      |
| `REAL_ENABLE_CLANG_TIDY`  | `OFF`   | Run clang-tidy while compiling project targets.              |
| `REAL_ENABLE_ASSERTS`     | `ON`²   | Enable `REAL_ASSERT` checks (see `include/real/assert.hpp`). |

¹ `OFF` when real-engine is added to another project with `add_subdirectory` or FetchContent.
² `ON` in Debug builds, `OFF` otherwise. It is independent of `NDEBUG`, so it can also be turned
on in an optimized build. `REAL_UNREACHABLE()` is fatal regardless of this option.

Pass options at configure time, for example `cmake --preset msvc-debug -DREAL_WARNINGS_AS_ERRORS=OFF`.

### Compiler warnings

`cmake/CompilerWarnings.cmake` defines the warning policy; every project target opts in with
`real_set_warnings(<target>)`. Both compilers use `/W4 /permissive-` plus a short list of extra
warnings that catch real bugs (see the module for the list and reasons). Warnings are errors by
default. To get past one temporarily without changing options, configure with
`cmake --preset <preset> --compile-no-warning-as-error`.

Third-party headers do not produce warnings: include directories of vcpkg packages are passed as
external includes (`/external:I` with `/external:W0` on MSVC, `-imsvc` on clang-cl). Third-party
code added as source (FetchContent, `add_subdirectory`) must be declared `SYSTEM` to get the same
treatment.

## Running the demo

`examples/window_demo` opens a window and logs keyboard, mouse, and resize input under the
`platform` log category. It draws nothing yet. After building a preset:

```powershell
.\build\msvc-debug\examples\window_demo\real_window_demo.exe
```

Press WASD, Space, Left Shift, or the arrow keys, click, scroll, or resize the window to see the
input logged. Hold the right mouse button to capture the mouse: the cursor disappears, and when
you release the button it comes back where it was and the distance the mouse moved is logged.
Escape or closing the window quits. Without a renderer nothing paces the loop, so it keeps one CPU
core busy while it runs.

The platform tests run on SDL's offscreen video driver, or on its dummy driver where they need
mouse capture, which the offscreen driver lacks. Neither needs a display, so they also run in CI.

## Running the sandbox

`apps/sandbox` is the application the engine is developed against; each example, by contrast,
shows one part of the engine's API. It opens a maximized window, starts the renderer, and runs the main
loop until the window is closed or Escape is pressed, then shuts down, logging each step under the
`application` log category. Each frame it clears the window to dark blue and draws a small test
scene to judge motion and depth by: a plain mid-grey ground, 50 m along each side, level with the
bottom of the lowest cube and of the model so that shadows have something to fall on,
and eight one-metre cubes with a different colour on each face, spread across about 20 m at
different distances and heights, two of them turning about their vertical axes. The ground is a
matte dielectric and the cubes a painted one with soft highlights, all shaded with glTF's
metallic-roughness model ([ADR-0026](docs/adr/0026-physically-based-shading-in-physical-light-units.md)). Among them, a
glTF model stands on the ground, lit and textured: by default the Avocado sample from
[`assets/`](assets/README.md), only about 6 cm tall. The camera starts framed on the model, looking
down at it from above and behind with the pivot at its centre, and is steered as in the viewports
of other editors: it flies, orbits, pans and dollies (see `CONTEXT.md`). Its near plane is 1 cm,
so the camera can come that close to a small model before cutting into it.

| Input | While the right mouse button is held |
| --- | --- |
| Mouse | Look around; the cursor is hidden and reappears where it was on release |
| W / S | Forward / back, along where the camera looks |
| A / D | Left / right |
| E / Q | Up / down, along the world's vertical axis |
| Shift | Four times as fast |
| Mouse wheel | Raise or lower the speed |

| Input | While the left mouse button, pressed with either Alt held, is held |
| --- | --- |
| Mouse | Orbit the pivot; the cursor is hidden and reappears where it was on release |

| Input | While the middle mouse button is held, with or without Alt |
| --- | --- |
| Mouse | Pan: the scene follows the cursor, which is hidden and reappears where it was on release |

| Input | While no button above is held, over the scene |
| --- | --- |
| Mouse wheel | Dolly: move towards or away from the pivot, which stays put |

The pivot starts on the point the camera first looks at and stays a fixed distance ahead of the
camera, so flying and panning carry it along ([ADR-0019](docs/adr/0019-orbiting-the-camera.md),
[ADR-0021](docs/adr/0021-panning-and-dollying-the-camera.md)). Panning moves a point at the
pivot's distance exactly as far as the cursor moves. Each wheel notch of a dolly changes the pivot
distance by a factor of 1.25, within 0.1–1000 m, so the camera stops short of the pivot rather than
passing it. An orbit ends only when the left button is released; letting go of Alt first does not
end it. Keys and the wheel do nothing during an orbit or a pan, and only one of flying, orbiting
and panning runs at a time: the others' buttons are ignored until the running one's button is
released. If several are pressed at once, flying wins over orbiting and orbiting over panning.

The flying keys are physical keys, so on an AZERTY keyboard the keys in the same places move the camera: Z Q S D, with E and A for up and down.
Without the right button held they do nothing, and a right click, an Alt+left click or a middle
click that starts over a tool UI panel, or while a drag that began on one is still going on, is left to the
panel; over a panel the wheel scrolls the panel instead of dollying. While the camera is being steered the tool UI gets neither the mouse nor the keyboard, so nothing under the hidden
cursor is hovered or clicked and WASD never reaches a text field. Escape is ignored while the
camera is being steered and while a text field has the keyboard; there it only leaves the field. The frame is presented with vsync, so the loop runs at the display's refresh
rate, unless vsync is turned off. Over
the scene it shows the tool UI: the Camera, Rendering and Lighting panels, pinned to the top-left, bottom-left and
bottom-right corners of the window and following them when it is resized ([ADR-0015](docs/adr/0015-dear-imgui-for-the-tool-ui.md)).
The Camera panel shows the camera's position in metres, its yaw, pitch and vertical field of view
in degrees, its exposure as an EV100 value (15 by default, for a sunny day; each step up halves
the light), the fly speed and mouse sensitivity, and the pivot distance, all following the camera
as it is steered; editing any of them changes the camera in the same frame, and the speed is
the same one the mouse wheel changes. Editing the pivot distance moves the pivot, not the camera.
*Reset camera* goes back to the starting view and pivot distance, keeping the exposure, speed and
sensitivity. In the
top-right corner is the stats overlay (see `CONTEXT.md`): frames per second and frame time, then CPU
time and GPU time, each averaged over the last half second with the longest frame next to it, or
`--` until they have been measured, and "vsync off" while vsync is off. Clicks pass through it to
the scene. The Rendering panel's *Vsync* checkbox turns vsync on or off while the sandbox runs;
without it, frames run as fast as they can and the stats overlay shows how fast that is. The image
does not tear ([ADR-0020](docs/adr/0020-turning-vsync-off.md)). Its *Tone mapper* list picks how
the exposed scene becomes the display's colours: PBR Neutral (the default), AgX, or none, which
clips at 1. Its *Normal maps* checkbox turns the model's normal textures off and on, to compare
([ADR-0027](docs/adr/0027-mikktspace-for-tangents.md)). Its Shadows section turns the directional
light's shadows off and on and sets how far they reach, the split blend that spaces the four
cascades from evenly (0) to logarithmically (1), the depth biases, the normal offset and the filter
radius; *Tint cascades* colours what each cascade covers, red, green, blue and yellow from the
camera out, to see where the splits fall
([ADR-0028](docs/adr/0028-directional-light-shadows.md)). The Lighting panel sets the scene's directional light, as where it stands in the sky
in degrees, its elevation (0° on the horizon, 90° straight overhead) and its azimuth (0° towards
−Z, where a camera with no yaw looks, turning clockwise seen from above, so that 90° is towards
+X; the sliders' tooltips say so too), its colour and its illuminance in lux (a clear sun's 100 000 by default),
and the ambient light that lights the sides the directional light does not reach: a sky colour and
luminance in nits for surfaces facing up, and a ground colour and luminance for surfaces facing
down. Its *Noon*, *Overcast* and *Sunset* buttons set the light, the ambient light and the
camera's exposure together; *Noon* is the default, with the light 45° up, to the right of and
behind the starting camera, so that shadows fall to the side of what casts them
([ADR-0026](docs/adr/0026-physically-based-shading-in-physical-light-units.md)). Its Environment
section picks the environment seen behind the scene: none, *Sunny* (the default) or *Studio*,
made at start-up from the two panoramas in `assets/` at a clear sky's 16 000 lux; its *Yaw* turns
the environment about +Y, counterclockwise seen from above, so that at 90° what was towards +X is
towards −Z; *Show as background* hides it to show the clear colour instead; and *Env. illuminance*
and *Clamp ceiling* make it again, once the slider is let go, at another brightness or with more or
less of its sun clamped away. While an environment is picked, it lights the scene in place of the
ambient light, whose controls are greyed out: metals reflect it, sharply when smooth and blurred
when rough ([ADR-0029](docs/adr/0029-image-based-lighting-from-an-hdr-environment.md)). Halfway down
the right edge, the Cube material panel sets every cube's metallic and roughness, from 0 to 1, to
see the whole range of the shading on one scene, whether they are double-sided, and their alpha
mode: *Opaque*, *Cut-out*, which leaves a cube out where its base colour alpha falls below the
alpha cutoff, or *Transparent*, which blends it over what lies behind it by that alpha. The
renderer draws transparent surfaces after everything opaque and the environment, farthest first,
and they cast no shadows ([ADR-0030](docs/adr/0030-cut-out-and-transparent-materials.md)). The
renderer logs the adapter it chose, the swap chain, the Direct3D 12 runtime it loaded, and which
validation is on under the `render` category. The last line before shutdown gives the number of frames, the run time, and the average
frame time:

```powershell
.\build\msvc-debug\apps\sandbox\real_sandbox.exe
```

A path given on the command line, absolute or relative to the working directory, loads that
model instead, such as `real_sandbox.exe assets\BoxTextured.glb` from the repository's root, or
`assets\MetalRoughSpheres.glb`, whose spheres run from dielectric to metal one way and from
smooth to rough the other, or `assets\BoomBox.glb`, whose dials glow with emission and whose
crevices are darkened by occlusion, or `assets\AlphaBlendModeTest.glb` and
`assets\CompareAlphaCoverage.glb`, which compare opaque, cut-out and transparent materials. Emission is in nits, so against *Noon*'s exposure it is as
faint as a screen in the sun; *Sunset*, or a lower exposure, shows it. The
build copies `assets/` next to the executable and the default model is found there, wherever the
sandbox is started from. A model that cannot be loaded is logged as an error, and the sandbox runs
on without it, with the camera above and behind the cubes.

`--max-frames <count>` stops it after that many frames, as if it had been closed. The
`sandbox.lifecycle` test uses it to run the whole lifecycle. Presenting needs a real window, so the
test creates one, hidden with `--hidden` so that nothing appears on screen, and it needs a DirectX 12 Ultimate GPU; it has the CTest
label `gpu`, so `ctest --label-exclude gpu` runs everything else on a machine without either.

`--gpu-validation` turns on Direct3D 12's GPU-based validation, which also checks what shaders
access, at a large cost in speed. It has an effect only in builds with assertions enabled, where
the debug layer is on; there, any validation warning or error is logged and then fails an
assertion. The `sandbox.gpu_validation` test runs the sandbox with it on.

`--no-vsync` starts the sandbox with vsync off. The `sandbox.no_vsync` test runs the sandbox with
it.

`--hidden` never shows the sandbox's window. The sandbox tests use it, as the renderer tests use
`WindowDesc::hidden`, so that running the `gpu` tests does not open windows over other programs.

The `real_render_gpu_tests` executable holds the tests that create a renderer, such as checking a
frame capture's pixels against the clear colour or against what `tests/shading_reference.hpp`, a
CPU copy of the shader's BRDF, says a surface should look like. Like the sandbox tests, they need a real window
and a suitable GPU and have the `gpu` label.

## Running the editor

`apps/editor` is the application for building scenes (see "editor" and "scene" in `CONTEXT.md`,
and [ADR-0031](docs/adr/0031-editing-scenes.md)). It opens a maximized window with an empty scene,
lit by the default sun and the *Sunny* environment, and adds one scene object for each model path
given on the command line, absolute or relative to the working directory:

```powershell
.\build\msvc-debug\apps\editor\real_editor.exe assets\BoomBox.glb assets\Avocado.glb
```

A path ending in `.scene.json` is a scene file to open instead of the empty scene, as *File >
Open...* does; models given beside it are added to it. Giving more than one is a usage error.

Each object stands at the origin and is named after its file, without the extension. Objects that
show the same file share one copy of its model, loaded once. The camera starts looking down at the
scene from above and in front, framed so that every object is in view, and is steered as in the
sandbox: the right mouse button flies, Alt with the left button orbits, the middle button pans and
the wheel dollies. The Lighting panel and the stats overlay are the sandbox's. A model that cannot
be loaded is logged as an error and named in a message in the middle of the window, which *OK* or
Enter dismisses; no object is added for it, and the editor runs on. Closing the window quits.

*File > Add model...* in the menu bar, or Ctrl+I, opens the operating system's dialog for choosing a
`.gltf` or `.glb` file. The editor keeps running while it is open. The chosen model becomes a new
object standing at the camera's pivot, named after its file, and is selected. A file the editor has
already loaded, by the same path, is not loaded again. A model that cannot be loaded is reported as
it is for the command line, and cancelling the dialog adds nothing.

The File menu also saves the scene to a scene file and opens one again
([ADR-0032](docs/adr/0032-saving-and-loading-scenes.md)), lighting included:

| Item       | Key          | Action                                                                |
|------------|--------------|-----------------------------------------------------------------------|
| New        | Ctrl+N       | Starts an empty scene with the default lighting, as the editor does.  |
| Open...    | Ctrl+O       | Chooses a `*.scene.json` file and opens it in place of the scene.     |
| Save       | Ctrl+S       | Saves to the scene's file; as Save As for a scene never saved.        |
| Save As... | Ctrl+Shift+S | Chooses a file to save to, adding `.scene.json` if the name lacks it. |

Opening clears the selection and frames the camera on the opened scene. A file that cannot be read
or is refused is named in a message, and the scene is left as it was; a failed save is named too,
and the scene keeps its old file. An environment the editor does not offer is named in a message,
and the scene has no environment. Every model the scene names that cannot be loaded is listed, with
why, in one message: its objects stay in the scene, undrawn, so they cannot be clicked in the
window, but can be selected in the outliner, renamed, transformed, duplicated and deleted, and
saving writes them back as they were. Opening the scene again once the file is back draws them.
The window's title names the scene's file, or *Untitled*.

While the scene has **unsaved changes**, the window's title ends in `*`. Adding, deleting,
duplicating, renaming and transforming objects, and editing the lighting, environment or exposure,
are changes; a gizmo or slider drag counts once it is let go. Moving the camera, changing the
selection and showing or hiding panels are not. New, Open and closing the window first ask *Save
changes to <name>?*: *Save* saves, through Save As for a scene never saved, and then goes on;
cancelling that dialog, or a failed save, cancels the action, as *Cancel* or Escape does. *Don't
save* goes on without saving. A run with `--max-frames` never asks.

Clicking an object in the window with the left mouse button, without Alt, selects it, and
clicking where no object is drawn clears the selection. The object picked is the one drawn
nearest the camera under the cursor, exactly as drawn: through a cut-out's hole the click picks
what lies behind it, and a transparent object is picked as if it were opaque. The selection
changes a frame or two after the click, once the GPU has answered. The selection is outlined in
orange, two pixels wide, around its silhouette as drawn, cut-out holes included; the outline shows
through objects in front of it.

The Outliner panel, in the top-left corner, lists every object by name in the order they were
added; one whose model is not loaded is shown in amber, marked *(not loaded)*. Clicking one makes
it the selection; clicking the empty space below the list clears it. The Inspector panel below it
shows the selection's name and its transform as a position in metres, a rotation in degrees (about
X, then Y, then Z, about the world's axes) and a scale, each of which can be edited: drag a field,
or double-click it to type. Below them are its model file and, if that is not loaded, why. These
keys act on the selection:

| Key    | Action                                                                     |
|--------|----------------------------------------------------------------------------|
| Delete | Deletes it.                                                                |
| Ctrl+D | Duplicates it, names the copy with the next free number, and selects it.   |
| F      | Frames it: the camera moves, without turning, until all of it is in view.  |
| W      | Makes the gizmo move it.                                                   |
| E      | Makes the gizmo rotate it.                                                 |
| R      | Makes the gizmo scale it.                                                  |

The keys do nothing while a text field is being typed into, the camera is being steered or the
gizmo is being dragged.

The gizmo is drawn over the selection. Dragging one of its arrows or planes with the left mouse
button moves the selection, dragging a ring rotates it and dragging a box scales it; where the drag
starts on the gizmo it does not pick. The Gizmo panel, at the top of the window, chooses between
moving, rotating and scaling, and whether the gizmo moves and rotates along the selection's own
axes or the world's; scaling is always along its own. Holding Ctrl during a drag snaps it to steps
of 0.25 m, 15 degrees or 0.1. A gizmo drag owns the mouse as a camera drag does: neither starts
while the other runs, and Alt with the left button still orbits over the gizmo. The gizmo is greyed
out while it cannot be dragged, such as during a camera drag or with the cursor over a panel.

`--max-frames <count>` and `--hidden` work as they do for the sandbox. The `editor.lifecycle` test
uses them to run the editor with two objects sharing a model, another model and a missing one, and
`editor.open_scene` to open a scene file from the command line; both have the `gpu` label.

## Inspecting the GPU

To see exactly what the renderer asks the GPU to do in a frame (each command, the pipeline state,
the buffers and the shaders), record a GPU capture of the sandbox with RenderDoc.
[`docs/gpu-capture.md`](docs/gpu-capture.md) explains how to take one and walks through the
sandbox's frame.

## Layout

| Path        | Contents                                                                 |
|-------------|--------------------------------------------------------------------------|
| `include/`  | Public engine headers, under `include/real/`.                            |
| `src/`      | Engine implementation (`real_engine` and `real_scene` static libraries). |
| `tests/`    | Catch2 unit tests.                                                       |
| `cmake/`    | CMake helper modules (e.g. warnings, Agility SDK, shaders).              |
| `assets/`   | Runtime assets; `assets/README.md` gives their licences.                 |
| `examples/` | Sample applications using the engine.                                    |
| `apps/`     | The sandbox the engine is developed against, and the editor.             |

## Code style

Engine-wide C++ conventions (numeric types, error handling, ownership, file and namespace layout)
are in [`docs/conventions.md`](docs/conventions.md); architectural decisions are recorded in
[`docs/adr/`](docs/adr/).

Formatting follows `.clang-format`; static analysis follows `.clang-tidy`. Both run locally
through CMake and in CI (`.github/workflows/code-quality.yml`) on every pull request and push to
`main`.

### Tool version

clang-format and clang-tidy must be **LLVM 22.x**, the same major version as the minimum
clang-cl. Other major versions format code differently and run different checks, so CMake skips
them while searching and keeps looking. The tools bundled with Visual Studio 18's
**C++ Clang tools for Windows** component qualify and are found automatically in the developer
shell. To use a specific executable, pass `-DCLANG_FORMAT_EXE=<path>` or
`-DCLANG_TIDY_EXE=<path>` at configure time. CI pins 22.1.8.

### Formatting

Any configured preset provides two targets, which cover every C++ file (`*.hpp`, `*.cpp`)
that git does not ignore:

```powershell
cmake --build --preset msvc-debug --target format        # rewrite files in place
cmake --build --preset msvc-debug --target format-check  # fail if any file needs formatting
```

If git or clang-format 22 is missing, configure prints why and leaves the targets out; the rest
of the build is unaffected. The targets exist only when real-engine is the top-level project.

### Static analysis

The `clang-cl-tidy` preset is a clang-cl Debug build that runs clang-tidy on every project
source file as it compiles (`REAL_ENABLE_CLANG_TIDY=ON`). Third-party code is not analyzed.

```powershell
cmake --preset clang-cl-tidy
cmake --build --preset clang-cl-tidy
```

Every finding is an error, like compiler warnings. When a finding is wrong for a specific line,
suppress only that check and say why:

```cpp
some_statement(); // NOLINT(<check-name>): why this finding does not apply here
```

Configure fails if clang-tidy 22 is not found, because the preset has no other purpose.

### CI

Both jobs run on the `windows-2025-vs2026` runner (Visual Studio 18, MSVC 19.52). Its bundled
LLVM is older than 22, so the jobs install the tools themselves: clang-format from PyPI, and the
full LLVM 22 toolchain from Chocolatey for the clang-tidy job, which compiles with that
standalone clang-cl. When the runner image ships LLVM 22, these installs can go.

The clang-tidy job also runs the tests, except those labelled `gpu`: the runner has no GPU, only
Microsoft's software adapter, which does not meet the renderer's baseline.
