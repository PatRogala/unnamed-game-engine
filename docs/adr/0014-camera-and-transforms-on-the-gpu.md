# ADR-0014: Camera and transforms on the GPU

- Status: Accepted; depth buffer and reversed projection added by
  [ADR-0017](0017-depth-buffer-with-reversed-z.md); drawables name meshes since
  [ADR-0022](0022-meshes-materials-and-textures-on-the-gpu.md)
- Date: 2026-12-06

## Context

The renderer draws triangles whose corners are already in clip space
([ADR-0013](0013-drawing-the-first-triangle.md)). To draw anything in 3D, geometry has to be
authored in its own local space, placed in world space by a transform, and seen through a camera,
with the conventions of [ADR-0006](0006-math-conventions.md). Two items in
[`docs/math-conventions.md`](../math-conventions.md) are still open and need deciding when the
first code depends on them: how matrices are laid out in shader constants, and reversed-Z. The
first 3D step is one spinning cube, which is convex: back-face culling alone draws it correctly,
so the depth buffer, and reversed-Z with it, remain the next step.

## Decision

- **Vertices are in local space, always.** `Vertex::position` no longer means clip space. There
  is no mode in which it does.
- **The frame description lists drawables.** `FrameDesc::triangles` is replaced by
  `std::span<const Drawable> drawables`. A `Drawable` holds `std::span<const Triangle> triangles`
  and `glm::mat4 transform`, which maps its local space to world space. Both spans are borrowed
  only until `renderFrame()` or `captureFrame()` returns, as before. A drawable with no triangles
  records no draw.
- **The application describes a camera; the renderer builds the matrices.** `FrameDesc::camera`
  is a `Camera { glm::vec3 position; glm::quat orientation; float verticalFieldOfView; float
  nearPlane; }`: its world-space placement, its vertical field of view in radians, and its near
  plane in metres. Its defaults are at the origin, facing −Z, a 60° field of view, and a 0.1 m
  near plane, so frames that only clear need no camera. The renderer takes the aspect ratio from
  the swap chain's pixel size. The application never sees a projection matrix, so reversed-Z and
  any other projection change stay inside the renderer.
- **There is no far plane.** The projection is `glm::infinitePerspective`, which follows the
  engine's GLM clip-control configuration. With reversed-Z and a float depth buffer, an infinite
  far plane loses almost no precision, so adopting it now keeps `Camera` unchanged when reversed-Z
  arrives.
- **The camera's matrices are public free functions** in `real/render/camera.hpp`:
  `viewFromWorld(const Camera&)`, the inverse of the camera's world transform, and
  `clipFromView(const Camera&, float aspectRatio)`. They are the renderer's definition of how a
  camera sees, usable and testable without a GPU. A field of view outside (0, π), a near plane
  that is not positive, an aspect ratio that is not positive, or an orientation that is not a unit
  quaternion is a programmer error and fails an assertion.
- **Matrices are named for the spaces they map between, destination first:** `clipFromView`,
  `viewFromWorld`, `clipFromLocal`. A product then reads correctly when the inner names match:
  `clipFromView * viewFromWorld` is `clipFromWorld`.
- **One combined matrix per drawable, in root constants.** For each drawable the CPU computes
  `clipFromLocal = clipFromView * viewFromWorld * transform`. The draw constants become that
  matrix (16 values), the vertex buffer's descriptor index, and the drawable's first vertex in the
  frame's vertex buffer: 18 32-bit values. Each draw starts at vertex 0 and the shader adds the
  first vertex itself, so the result does not depend on whether `SV_VertexID` counts from the
  draw's start location.
- **Matrix layout in shaders.** HLSL declares the matrix `column_major float4x4` and multiplies
  `mul(clipFromLocal, float4(position, 1))`. Column-major packing stores each column in one
  16-byte row, which is GLM's memory order, so a `glm::mat4` is copied as is, never transposed.
  The `column_major` keyword is written out although it is DXC's default, so the convention is
  visible where it is relied on. `static_assert`s pin the C++ side of the draw constants.

## Considered options

- **Transforming vertices on the CPU** and keeping clip-space input. No renderer change, but no
  view/projection path on the GPU and nothing settled for the shader-constant layout.
- **The application passes view and projection matrices.** Every application would have to
  follow the window's pixel size and the depth convention itself, and reversed-Z would break every
  caller.
- **A camera described by a target point.** Fails looking straight up or down, cannot roll, and
  does not fit a camera attached to a moving object. `glm::quatLookAt` builds an orientation from
  a direction where an application wants that.
- **A finite far plane.** Simpler to picture, but `Camera` would change again with reversed-Z.
- **View-projection in a per-frame constant buffer and the transform in root constants.** Pays
  off with lighting, which needs the transform separately; until then it adds a buffer for
  nothing.
- **A `Transform { position, rotation, scale }` struct.** Easier to edit, but nothing edits
  transforms yet, and the GPU needs the matrix anyway.
- **A scene type that owns objects.** Speculative before there is anything for it to own across
  frames.

## Consequences

- The existing GPU tests place their triangles through a camera; a new GPU test checks that a
  drawable lands on the pixel the conventions predict, which fails if the matrix is transposed or
  an axis is flipped.
- Re-uploading every drawable's triangles every frame still does not scale; ADR-0013's mesh
  resource replaces it.
- Lighting will need the transform (and its inverse transpose for normals) on its own, which
  moves per-object data out of root constants.
- [`docs/math-conventions.md`](../math-conventions.md) records the infinite far plane, the
  matrix naming, the shader-constant layout, and local-space vertices.
- ADR-0013's frame description and clip-space vertices are superseded by this ADR.
