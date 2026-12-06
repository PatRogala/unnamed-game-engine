# First 3D Scene Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Render a spinning cube through a camera, with local-space vertices transformed to clip space in the vertex shader.

**Architecture:** A public `Camera` and two free functions (`viewFromWorld`, `clipFromView`) in `real::render` define how a camera sees. `FrameDesc` carries a camera and a span of `Drawable`s (local-space triangles plus a transform); the renderer computes one `clipFromLocal` matrix per drawable on the CPU and passes it to the vertex shader in root constants. The sandbox builds and spins a cube.

**Tech Stack:** C++23, GLM, Direct3D 12, HLSL (DXC, SM 6.6), Catch2 v3, CMake presets + Ninja.

**Spec:** [`docs/adr/0014-camera-and-transforms-on-the-gpu.md`](../../adr/0014-camera-and-transforms-on-the-gpu.md) (status Proposed until Task 2 accepts it). Glossary terms *Camera*, *Transform*, *Drawable*, *local/world/view/clip space*, *NDC* are in [`CONTEXT.md`](../../../CONTEXT.md).

## Global Constraints

- Conventions in `docs/math-conventions.md` and `docs/conventions.md` hold: right-handed, +Y up, −Z forward, metres, radians, `T * R * S`, `M * v`, NDC depth [0, 1].
- Call GLM's **unsuffixed** functions only (`glm::infinitePerspective`, `glm::quatLookAt`, …), never `RH_ZO`/`LH` variants.
- Matrix names are destination-from-source: `clipFromView`, `viewFromWorld`, `clipFromLocal`.
- Programmer errors use `REAL_ASSERT`; no new `real::render::Error` values.
- Include guards, not `#pragma once`; follow `.clang-format` and `.clang-tidy`; warnings are errors.
- Both `msvc-debug` and `clang-cl-debug` must build and pass; `clang-cl-tidy` must be clean.
- No depth buffer and no reversed-Z in this plan.
- One commit per task, ending with the `Co-Authored-By` trailer the session requires.

## Review Focus

1. **Non-square window** — the cube must not stretch: the aspect ratio comes from the swap chain's pixel size every frame. Pinned by the Task 2 GPU tests, whose expected pixels divide by the capture's own aspect ratio.
2. **Geometry behind the camera** — must not appear mirrored on screen. Pinned by the Task 1 `w < 0` test and the Task 2 "behind the camera" GPU test.
3. **Several drawables in one frame** — each must draw its own triangles, not the first drawable's. Pinned by the Task 2 two-drawables GPU test.
4. **An empty drawable among others** — must be skipped without shifting the next drawable's vertices. Pinned by the same Task 2 test, which puts an empty drawable between the two.
5. **Geometry nearer than the near plane** — must be clipped, not drawn with negative depth. Pinned by the Task 1 "nearer than the near plane" test (NDC z < 0, which the rasterizer clips).

---

### Task 1: Camera math

**Files:**
- Create: `include/real/render/camera.hpp`
- Create: `src/render/camera.cpp`
- Create: `tests/render_camera_tests.cpp`
- Modify: `src/CMakeLists.txt` (add `render/camera.cpp` to the engine sources, next to `render/adapter.cpp`)
- Modify: `tests/CMakeLists.txt` (add `render_camera_tests.cpp` to `real_engine_tests`, not the GPU tests: it needs no GPU)
- Modify: `docs/math-conventions.md`

**Interfaces:**
- Produces, in namespace `real::render`, header `real/render/camera.hpp`:
  ```cpp
  struct Camera {
      glm::vec3 position{0.0F, 0.0F, 0.0F};          // world space, metres
      glm::quat orientation{1.0F, 0.0F, 0.0F, 0.0F}; // world-space rotation; identity faces -Z
      float verticalFieldOfView = std::numbers::pi_v<float> / 3.0F; // radians
      float nearPlane = 0.1F;                         // metres, > 0
  };
  [[nodiscard]] glm::mat4 viewFromWorld(const Camera& camera);
  [[nodiscard]] glm::mat4 clipFromView(const Camera& camera, float aspectRatio); // width / height
  ```

- [ ] **Step 1: Write the failing tests** in `tests/render_camera_tests.cpp`, tagged `[render][camera]`. Use the `requireNear` pattern from `tests/math_conventions_tests.cpp` (tolerance `1e-5`). Shared values: `aspect = 2.0F`, `fov = std::numbers::pi_v<float> / 2.0F` (so `tan(fov / 2) == 1`), `near = 0.1F`. "NDC" below means `clip / clip.w`.

  | Test name | Setup | Assertions |
  |---|---|---|
  | `A default camera sits at the origin facing -Z` | `Camera{}` | `viewFromWorld` ≈ identity |
  | `The view matrix moves the world opposite to the camera` | `position = {0, 0, 5}` | world `(0,0,0,1)` → view `(0,0,-5,1)` |
  | `A turned camera looks along its rotated forward axis` | `orientation = glm::angleAxis(pi/2, +Y)` (now faces −X) | world `(-3,0,0,1)` → view `(0,0,-3,1)` |
  | `The view matrix is the inverse of the camera's world transform` | `position = {1,2,3}`, `orientation = glm::angleAxis(0.7F, normalize({1,1,0}))` | each element ≈ `glm::inverse(glm::translate(I, position) * glm::mat4_cast(orientation))` |
  | `A point straight ahead projects to the centre` | `fov`, view `(0,0,-5,1)` | NDC x = 0, y = 0 |
  | `The field of view's edges project to the edges of NDC` | `fov`, `aspect` | view `(0, 5, -5, 1)` → NDC y = 1; view `(10, 0, -5, 1)` → NDC x = 1 |
  | `The near plane projects to depth 0 and distance towards 1` | `fov`, `near` | view `(0,0,-near,1)` → NDC z = 0; view `(0,0,-1e6,1)` → NDC z > 0.9999 and < 1 |
  | `A point nearer than the near plane gets a negative depth` | `fov`, `near` | view `(0,0,-near/2,1)` → NDC z < 0 |
  | `A point behind the camera gets a negative w` | `fov` | view `(0,0,1,1)` → clip w < 0 |

- [ ] **Step 2: Run them and see them fail**

  Run: `cmake --build --preset msvc-debug`
  Expected: compile error, `real/render/camera.hpp` not found.

- [ ] **Step 3: Implement `camera.hpp` / `camera.cpp`** with the interface above. Include `<glm/ext/quaternion_float.hpp>` and `<glm/mat4x4.hpp>` in the header, not `gtc/quaternion.hpp`. Header comments: what each field means and its unit; that `viewFromWorld` is the inverse of the camera's world transform; that `clipFromView` has no far plane (ADR-0014) and its depth convention is in `docs/math-conventions.md`.
  - `viewFromWorld`: `glm::mat4_cast(glm::conjugate(orientation)) * glm::translate(glm::mat4{1.0F}, -position)` (the conjugate of a unit quaternion is its inverse). `REAL_ASSERT` that `|glm::length(orientation) - 1| < 1e-3F`.
  - `clipFromView`: `glm::infinitePerspective(verticalFieldOfView, aspectRatio, nearPlane)`. `REAL_ASSERT` that `0 < verticalFieldOfView < pi`, `nearPlane > 0`, `aspectRatio > 0`.

- [ ] **Step 4: Run them and see them pass**

  Run: `cmake --build --preset msvc-debug; .\build\msvc-debug\tests\real_engine_tests.exe "[camera]"`
  Expected: all 9 test cases pass.

- [ ] **Step 5: Update `docs/math-conventions.md`**
  - Summary table: add a row `Far plane | None: infinite perspective` and a row `Matrix names | Destination from source: clipFromView * viewFromWorld`.
  - *Projection and depth*: state that the camera's projection is `glm::infinitePerspective` (unsuffixed, follows the clip-control configuration); the near plane maps to depth 0 and points approach depth 1 with distance; it is built by `real::render::clipFromView` and tested in `tests/render_camera_tests.cpp`. Add `glm::infinitePerspective` and `glm::quatLookAt` to the list of unsuffixed functions engine code calls; note that `glm::quatLookAt` takes a direction, not a target point.
  - New short section *Naming matrices*: the `xFromY` rule and why (inner names match in a correct product).
  - Link ADR-0014.

- [ ] **Step 6: Verify both compilers and tidy**

  Run: `cmake --build --preset clang-cl-debug; ctest --preset clang-cl-debug --label-exclude gpu; cmake --build --preset clang-cl-tidy; cmake --build --preset msvc-debug --target format-check`
  Expected: builds without warnings, tests pass, tidy and format-check clean.

- [ ] **Step 7: Commit** — `git add` the files above; message `Add a camera and its view and projection matrices`.

---

### Task 2: Draw drawables through the camera

**Files:**
- Modify: `include/real/render/renderer.hpp` (`Vertex` comment, new `Drawable`, `FrameDesc`)
- Modify: `src/render/shaders/triangle.hlsl`
- Modify: `src/render/pipeline.hpp` (`kDrawConstantCount`, comments)
- Modify: `src/render/renderer.cpp` (`uploadTriangles`, `recordTriangles`, `recordFrame`, `submitFrame`, layout `static_assert`s)
- Modify: `tests/render_gpu_tests.cpp`
- Modify: `apps/sandbox/main.cpp` (minimal: keep compiling and showing the triangle)
- Modify: `docs/math-conventions.md`, `docs/adr/0013-drawing-the-first-triangle.md`, `docs/adr/0014-camera-and-transforms-on-the-gpu.md`

**Interfaces:**
- Consumes: `real::render::Camera`, `viewFromWorld`, `clipFromView` from Task 1.
- Produces, in `real/render/renderer.hpp`:
  ```cpp
  struct Drawable {
      std::span<const Triangle> triangles{}; // local space; borrowed until renderFrame/captureFrame returns
      glm::mat4 transform{1.0F};             // local space -> world space
  };
  struct FrameDesc {
      glm::vec4 clearColor{0.0F, 0.0F, 0.0F, 1.0F};
      Camera camera{};
      std::span<const Drawable> drawables{}; // drawn in order, later over earlier
  };
  ```
  `FrameDesc::triangles` is removed. `Vertex::position` is local space.
- Internal (renderer.cpp / triangle.hlsl), must match byte for byte:
  ```cpp
  struct DrawConstants {           // HLSL: ConstantBuffer<DrawConstants> at b0
      glm::mat4 clipFromLocal;     // HLSL: column_major float4x4 clipFromLocal;
      std::uint32_t vertexBufferIndex;
      std::uint32_t firstVertex;
  };                               // 72 bytes = 18 root constants
  ```

- [ ] **Step 1: Rewrite and add the GPU tests** in `tests/render_gpu_tests.cpp`.
  - Add a helper `real::render::Camera rightAngleCamera()`: default camera with `verticalFieldOfView = pi/2`.
  - Add a helper `glm::vec2 ndcOf(glm::vec3 world, const FrameCapture& capture)`: the hand-derived projection for that camera, `{world.x / (-world.z * aspect), world.y / -world.z}` with `aspect = pixelSize.x / pixelSize.y` as floats. It must not call `clipFromView` — it is the independent prediction. Rename `pixelAt`'s parameter to `ndc`.
  - Existing triangle tests: wrap `counterclockwiseTriangle` in `Drawable{.triangles = ..., .transform = glm::translate(I, {0, 0, -1})}` with `.camera = rightAngleCamera()`; compute the centroid and outside points with `ndcOf` from world `(0, -0.8/3, -1)` and `(-0.95 * aspect, 0.95, -1)`. The growth test builds one drawable over its growing `triangles` vector.
  - New tests:

  | Test name | Frame | Assertions |
  |---|---|---|
  | `A drawable appears where its transform and the camera put it` | one small quad (two CCW triangles, local corners ±0.1 in x and y at z = 0), transform `glm::translate(I, {0.5, 0.25, -1})`, `rightAngleCamera()` | pixel at `ndcOf({0.5, 0.25, -1})` has the quad colour; pixels at `ndcOf({-0.5, 0.25, -1})` (x mirrored) and `ndcOf({0.5, -0.25, -1})` (y mirrored) have the clear colour |
  | `Each drawable draws its own triangles` | three drawables: quad A (red) at `{-0.5, 0, -1}`, an empty drawable, quad B (green) at `{0.5, 0, -1}` | pixel at A's centre is red, pixel at B's centre is green |
  | `Geometry behind the camera is not drawn` | the large triangle with transform `glm::translate(I, {0, 0, 1})` | `everyPixelIs` clear colour |

- [ ] **Step 2: Run them and see them fail**

  Run: `cmake --build --preset msvc-debug`
  Expected: compile errors (`Drawable`, `FrameDesc::camera`, `FrameDesc::drawables` do not exist).

- [ ] **Step 3: Change the public API** in `renderer.hpp` per Interfaces. Include `real/render/camera.hpp` and `<glm/mat4x4.hpp>`. Update the `Vertex::position` comment to local space (link ADR-0014). Keep the `NOLINT(readability-redundant-member-init)` on span members that need it, with its existing explanation.

- [ ] **Step 4: Change the shader** in `triangle.hlsl`: `DrawConstants` gets `column_major float4x4 clipFromLocal;` first, then `uint vertexBufferIndex; uint firstVertex;`. The vertex shader reads `vertices[draw.firstVertex + vertexId]` and outputs `mul(draw.clipFromLocal, float4(vertex.position, 1.0))`. Update comments (local space; why `column_major` is written out).

- [ ] **Step 5: Change the root signature constant count** in `pipeline.hpp`: `kDrawConstantCount = 18`, with its comment listing the three fields. `static_assert(kDrawConstantCount <= 64)` (Direct3D 12's root-signature limit, which the root constants share with nothing else yet).

- [ ] **Step 6: Change the renderer** in `renderer.cpp`.
  - Define the C++ `DrawConstants` per Interfaces, with `static_assert`s: trivially copyable; `sizeof == 18 * sizeof(std::uint32_t)`; `offsetof(clipFromLocal) == 0`, `offsetof(vertexBufferIndex) == 64`, `offsetof(firstVertex) == 68`; `sizeof(DrawConstants) / 4 == detail::kDrawConstantCount`.
  - Upload: total vertices = sum over drawables of `triangles.size() * 3`; grow once for the total; `memcpy` each drawable's triangles one after another. Skip when the total is 0 (existing guard).
  - Record: compute `clipFromWorld = clipFromView(frame.camera, swapChainSize.x / swapChainSize.y) * viewFromWorld(frame.camera)` once per frame; set heaps, root signature, pipeline, viewport, scissor, render target once; then for each drawable with triangles, `SetGraphicsRoot32BitConstants(kDrawConstantsParameter, kDrawConstantCount, &constants, 0)` with `clipFromLocal = clipFromWorld * drawable.transform` and `vertexBufferIndex = slotIndex` (the slot's descriptor, as today), and `DrawInstanced(count * 3, 1, 0, 0)`; advance `firstVertex` by every drawable's vertex count, including skipped empty ones (which add 0).
  - `recordFrame` records drawing when any drawable has triangles.

- [ ] **Step 7: Keep the sandbox compiling**: wrap its triangle in one `Drawable` with `transform = glm::translate(I, {0, 0, -2})` and the default camera. (Task 3 replaces it with the cube.)

- [ ] **Step 8: Run the GPU tests and the sandbox smoke tests**

  Run: `cmake --build --preset msvc-debug; ctest --preset msvc-debug`
  Expected: everything passes, including the `gpu`-labelled tests and `sandbox.gpu_validation` (no validation warnings).

- [ ] **Step 9: Update the docs**
  - `docs/math-conventions.md`: replace the open *Constant-buffer data layout* item with the decision (root constants as `ConstantBuffer<DrawConstants>`, `column_major float4x4`, `mul(M, v)`, GLM's `mat4` copied untransposed, the `static_assert`s in `renderer.cpp`); update the *Vertex layout* bullet to local-space positions; remove "Still to be decided" if nothing is left under it.
  - ADR-0013: status `Accepted; frame description and clip-space vertices superseded by [ADR-0014](0014-camera-and-transforms-on-the-gpu.md)`.
  - ADR-0014: status `Accepted`.

- [ ] **Step 10: Verify both compilers and tidy** — same commands as Task 1 Step 6, plus `ctest --preset clang-cl-debug` (with the GPU tests).

- [ ] **Step 11: Commit** — message `Draw drawables through a camera`.

---

### Task 3: Spinning cube in the sandbox

**Files:**
- Modify: `apps/sandbox/main.cpp`
- Modify: `README.md` (the sandbox's description)

**Interfaces:**
- Consumes: `Camera`, `Drawable`, `FrameDesc` from Tasks 1–2; `real::FrameClock` (already used).

- [ ] **Step 1: Build the cube** as a function `std::array<real::render::Triangle, 12> makeCube()` in the sandbox's anonymous namespace: a cube of half-extent 0.5 m centred on the origin, two triangles per face, every triangle counterclockwise **seen from outside the cube**, one linear colour per face (six distinct colours so the rotation direction can be told by eye).

- [ ] **Step 2: Spin it and place the camera.** Before the loop: camera `position = {0, 1.5, 4}`, `orientation = glm::quatLookAt(glm::normalize(-position), {0, 1, 0})` (looks at the origin). Each frame: `angle = runTime in seconds * glm::radians(45.0F)` and `transform = glm::rotate(glm::mat4{1.0F}, angle, {0, 1, 0})` (counterclockwise seen from above). Build `FrameDesc` per frame with the existing clear colour, the camera and one drawable.

- [ ] **Step 3: Run the smoke tests**

  Run: `cmake --build --preset msvc-debug; ctest --preset msvc-debug -R sandbox`
  Expected: `sandbox.lifecycle` and `sandbox.gpu_validation` pass.

- [ ] **Step 4: Check by eye** — run `.\build\msvc-debug\apps\sandbox\real_sandbox.exe`. Expected: a solid cube seen from slightly above, three faces visible at most, never a face showing through another, turning counterclockwise seen from above; resizing the window to a tall or wide shape does not stretch it. A face missing or showing its inside means that face's winding is wrong.

- [ ] **Step 5: Update README.md**: the sandbox section says it draws a spinning cube (it currently describes the triangle).

- [ ] **Step 6: Verify both compilers and tidy** — as Task 1 Step 6.

- [ ] **Step 7: Commit** — message `Spin a cube in the sandbox`.
