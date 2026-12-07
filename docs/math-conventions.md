# Math conventions

How the engine's math is set up: axes, units, matrices, and projection. The reasons are in
[ADR-0006](adr/0006-math-conventions.md); the math library itself is chosen in
[ADR-0005](adr/0005-glm-for-math.md). The terms *local space*, *world space*, *view space*,
*clip space*, and *NDC* are defined in [`CONTEXT.md`](../CONTEXT.md).

`tests/math_conventions_tests.cpp` has one test per convention below that can be checked without
a GPU. If a change makes one of them fail, the convention changed: update this document and
ADR-0006 deliberately, or undo the change.

## Summary

| Convention            | Choice                                                         |
|-----------------------|----------------------------------------------------------------|
| Handedness            | Right-handed: X × Y = Z                                        |
| World axes            | +X right, +Y up, −Z forward                                    |
| Camera (view space)   | At the origin, looking down −Z, +Y up, +X right                |
| Length unit           | 1 unit = 1 metre                                               |
| Angles                | Radians in all code                                            |
| Rotation direction    | Positive angle = counterclockwise looking down the axis       |
| Vectors               | Column vectors, multiplied on the right: `M * v`               |
| Matrix storage        | Column-major, indexed `m[column][row]`                         |
| Transform order       | `T * R * S`: scale, then rotate, then translate                |
| Quaternion            | Constructed `(w, x, y, z)`, stored `x, y, z, w`                |
| NDC depth             | [0, 1], reversed-Z: near plane at 1, distance towards 0        |
| Depth test            | `GREATER`, depth buffer `D32_FLOAT` cleared to 0               |
| Far plane             | None: an infinite perspective projection                       |
| Matrix names          | Destination from source: `clipFromView * viewFromWorld`        |
| Front face            | Corners counterclockwise on screen; back faces are culled      |
| Panorama              | Middle column looks along −Z, right half towards +X            |
| Cubemap faces         | Direct3D's, sampled with directions in world space             |

## Axes and units

The coordinate system is **right-handed**: point the fingers of your right hand along +X and curl
them toward +Y, and your thumb points along +Z. In world space +Y is up. With +X to the right,
+Z then points toward the viewer, so "forward" is **−Z**.

View space uses the same axes from the camera's point of view: the camera sits at the origin,
looks down −Z, with +Y up and +X to its right. A camera with no rotation therefore has the
identity view matrix. Anything in front of the camera has a negative view-space z.

One unit of length is one metre. glTF models and Jolt Physics use the same unit, so their data
and default tolerances need no scaling.

These match glTF (right-handed, +Y up, metres), so glTF assets load without converting axes.
Formats that use +Z up (Blender's own files, many CAD tools) need converting when imported.

## Angles

Every engine function that takes or returns an angle uses **radians**. This includes the field
of view passed to projection functions. Degrees appear only where a person reads or types a
value, such as an editor field or a configuration file, and are converted there with
`glm::radians` / `glm::degrees`.

A positive angle rotates **counterclockwise when looking down the rotation axis toward the
origin** (the right-hand rule). For example, rotating +X by +90° about +Z gives +Y.

## Matrices and vectors

GLM fixes these conventions; they are listed because getting them backwards produces code that
compiles and is wrong.

- Vectors are **column vectors**. A matrix transforms a vector as `M * v`, never `v * M`.
- Points have w = 1 and directions have w = 0, so translation moves points but not directions.
- Matrices are stored **column-major** and indexed **`m[column][row]`**. `m[3]` is the fourth
  column, which holds a transform's translation; `m[3][0]` is its x component. In memory, the
  sixteen floats are the four columns one after another, so the translation is elements 12–14.
- Transforms compose right to left: in `T * R * S` the vector is scaled first, then rotated,
  then translated. A model matrix is built in this order.
- GLM's transform functions multiply on the right: `glm::rotate(m, ...)` returns `m * R`. A
  chain `glm::scale(glm::rotate(glm::translate(I, t), a, axis), s)` is therefore also
  `T * R * S`, even though it reads in the opposite order.

## Naming matrices

A matrix is named for the spaces it maps between, **destination first**: `viewFromWorld` maps
world space to view space, `clipFromView` maps view space to clip space. Since vectors are
multiplied on the right, a correct product is one where neighbouring names match:
`clipFromView * viewFromWorld` is `clipFromWorld`, and `clipFromWorld * worldFromLocal` is
`clipFromLocal`. A product like `viewFromWorld * clipFromView` is visibly wrong.

## Quaternions

`glm::quat` represents rotations. Its constructor takes the scalar part first, as
**`glm::quat{w, x, y, z}`**, so `glm::quat{1, 0, 0, 0}` is the identity. Its components are
stored in memory as **`x, y, z, w`**. This matters when copying quaternions to or from other
libraries or file formats: glTF and Jolt also store `x, y, z, w`, so copy by component name,
never by constructor argument position.

## Projection and depth

Projections map view space to clip space; dividing by w gives NDC.

- **Depth range [0, 1]**: GLM's projections put the near plane at NDC z = 0 and a far plane, if
  any, at 1. This is the range Vulkan, Direct3D 12, and Metal use. It is set by
  `GLM_FORCE_DEPTH_ZERO_TO_ONE` on `real::engine`; without it GLM produces OpenGL's [−1, 1]. The
  camera's projection reverses it (below).
- NDC +x is the camera's right and NDC +y its up, before any graphics-API flip (see below).
- A point in front of the camera has a positive clip-space w.

A camera's projection is **reversed-Z with no far plane**. `real::render::clipFromView` takes
`glm::infinitePerspective` and replaces its clip-space z by w − z, which turns NDC depth d into
1 − d: the near plane maps to depth **1**, and a point at distance d to `near / d`, which
approaches **0** without ever reaching a plane that cuts the scene off. A float depth buffer keeps
far more precision this way, because a float's densest values, near 0, meet the distances where
the projection packs depths closest together. A point nearer than the near plane gets a depth
above 1 (clip-space z > w) and is clipped; a point behind the camera gets a negative w.

The depth buffer matches: `D32_FLOAT`, cleared to **0** each frame (infinitely far away), with the
depth test **`GREATER`**, so a pixel is drawn only where it is nearer than what is already there,
and of two at the same depth the first drawn stays. The camera's matrices are tested in
`tests/render_camera_tests.cpp` and the depth test on the GPU in `tests/render_gpu_tests.cpp`; the
reasons are in [ADR-0014](adr/0014-camera-and-transforms-on-the-gpu.md) and
[ADR-0017](adr/0017-depth-buffer-with-reversed-z.md).

Engine code calls GLM's **unsuffixed** functions: `glm::perspective`,
`glm::infinitePerspective`, `glm::ortho`, `glm::lookAt`, `glm::quatLookAt`, `glm::frustum`.
They follow the `GLM_FORCE_*` definitions, so the conventions live in one place, the CMake
target. Do not call the explicit variants (`perspectiveRH_ZO`, `lookAtLH`, …): they ignore that
configuration, and a future change to it would silently skip them. Unlike `glm::lookAt`,
`glm::quatLookAt` takes the **direction** to look in, not a point to look at.

## Graphics-API conventions

The graphics API is Direct3D 12 with HLSL shaders
([ADR-0007](adr/0007-direct3d-12-on-windows.md)).

- **Clip-space Y direction and framebuffer origin.** Direct3D's clip-space +y points up the
  screen, which is what GLM's projections produce, and the viewport transform maps it to a
  framebuffer whose origin is the top-left pixel. No Y flip is needed in the projection matrix
  or the viewport.
- **Reversed-Z** is used for the camera's projection and the depth buffer, as described under
  *Projection and depth* above. GLM's own projections, which `tests/math_conventions_tests.cpp`
  checks, stay unreversed; only `real::render::clipFromView` reverses them.
- **The shadow map** ([ADR-0028](adr/0028-directional-light-shadows.md)) is reversed-Z too, with
  an orthographic projection from `real::render::shadowClipFromWorld`: `D32_FLOAT`, cleared to 0,
  drawn with `GREATER`, so it records the depth nearest the light. A point is lit where its own
  depth in that projection is `GREATER_EQUAL` the texel's. Its clip-space w is always 1, and its
  +y points up the map while texture coordinates run down it, so a point's texture coordinate is
  `clip.xy * (0.5, -0.5) + 0.5`. Tested in `tests/render_shadow_fitting_tests.cpp` and on the GPU
  in `tests/render_gpu_tests.cpp`.
- **Front face.** A triangle's front face is the side from which its corners appear
  counterclockwise (see *Front face* in [`CONTEXT.md`](../CONTEXT.md)), and only front faces are
  drawn. This is the opposite of Direct3D's default, so every pipeline sets
  `FrontCounterClockwise = TRUE` with `D3D12_CULL_MODE_BACK`. It matches glTF, whose meshes
  therefore need no flipping, and the right-handed coordinates above: a triangle whose corners
  run counterclockwise when seen from its front has its normal, by the right-hand rule, pointing
  toward the viewer. Set in `src/render/pipeline.cpp` and tested on the GPU in
  `tests/render_gpu_tests.cpp`, where a clockwise triangle draws nothing
  ([ADR-0013](adr/0013-drawing-the-first-triangle.md)).
- **Vertex layout.** `real::render::Vertex` reaches the vertex shader as a structured buffer,
  which packs it tightly: 32 bytes, a `float3` position and a `float3` normal in the mesh's local
  space, then a `float2` texture coordinate, with no padding. `static_assert`s in
  `src/render/renderer.cpp` pin the C++ side to the HLSL struct in `src/render/shaders/mesh.hlsl`
  ([ADR-0022](adr/0022-meshes-materials-and-textures-on-the-gpu.md)).
- **Matrices in shader constants.** The vertex shader gets each drawable's `clipFromLocal`
  matrix, computed on the CPU as `clipFromView * viewFromWorld * transform`, in root constants
  that HLSL reads as a `ConstantBuffer<DrawConstants>` and so packs by constant-buffer rules, in
  16-byte rows. The matrix is declared `column_major float4x4`: each column takes one row, which
  is how GLM stores a `glm::mat4`, so it is copied as it is, never transposed. Shaders multiply
  column vectors on the right, as in C++: `mul(clipFromLocal, float4(position, 1))`. The
  `column_major` keyword is DXC's default, written out because the renderer relies on it.
  Constant-buffer packing never lets a value straddle a 16-byte row, so `DrawConstants` keeps its
  matrix first, the base colour's `float4` in the next row at byte 64, and the integer after it
  at byte 80, with no padding;
  `static_assert`s in `src/render/renderer.cpp` pin that. The frame's `shadowClipFromWorld`
  reaches the pixel shader the same way, first in the frame's `ConstantBuffer<FrameConstants>`,
  which lives in a buffer rather than in root constants. The GPU test "A drawable
  appears where its transform and the camera put it" fails if the matrix arrives transposed. See
  [ADR-0014](adr/0014-camera-and-transforms-on-the-gpu.md).
- **Environment panoramas and cubemaps.** An environment
  ([ADR-0029](adr/0029-image-based-lighting-from-an-hdr-environment.md)) is made from an
  equirectangular panorama. With u running from 0 at its left edge to 1 at its right one and v from
  0 at its top to 1 at its bottom, the pixel at (u, v) sees the direction at angle θ = v·π from +Y
  and turned by φ = (u − 0.5)·2π about +Y from −Z towards +X:
  `(sin θ sin φ, cos θ, −sin θ cos φ)`. So the middle column looks along −Z, where a camera with no
  rotation looks, and the panorama is not mirrored: the columns to its right turn towards +X, the
  camera's right. The quarter columns look along +X and −X, and the left and right edges meet
  behind the camera, along +Z. The top row looks straight up and the bottom row straight down. This
  is how a panorama looks from inside, as Poly Haven's and most others are stored. The
  environment's cubemaps follow Direct3D's convention for faces, +X, −X, +Y, −Y, +Z, −Z as array
  slices 0 to 5, and for which way each face's texels run, which `src/render/shaders/environment.hlsl`
  sets out; sampling one with a direction in world space finds what the environment shows in that
  direction. `real::render::upwardIlluminance` weights each row by its angles, and the GPU test "A
  panorama lit only towards +X lights only the source cubemap's +X face, where Direct3D puts it"
  checks the mapping and the faces together. A frame's `environmentYaw` turns the environment
  about +Y by the rotation rule above, so that at +π/2 what it showed towards +X it shows towards
  −Z; the GPU test "An environment bright only towards +X shows on the right of a camera looking
  along -Z, and a positive quarter turn of yaw brings it in front" checks the background and the
  sign together, and "A smooth metal mirror shows an environment's bright spot where the
  reflection points, and a rough one spreads it wider" checks that lighting turns with it.
