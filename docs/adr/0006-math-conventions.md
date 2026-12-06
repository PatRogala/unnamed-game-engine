# ADR-0006: Right-handed, +Y up, metres, radians, and a [0, 1] depth range

- Status: Accepted; clip-space Y and reversed-Z settled by
  [ADR-0007](0007-direct3d-12-on-windows.md), the front face by
  [ADR-0013](0013-drawing-the-first-triangle.md), the far plane and shader-constant layout by
  [ADR-0014](0014-camera-and-transforms-on-the-gpu.md), reversed-Z implemented by
  [ADR-0017](0017-depth-buffer-with-reversed-z.md)
- Date: 2026-12-05

## Context

[ADR-0005](0005-glm-for-math.md) adopted GLM with its default configuration and left the math
conventions to be chosen before any graphics code depends on them. Changing handedness, the up
axis, or the depth range later changes the result of every projection, look-at, and
cross-product call, and every asset import, so they have to be fixed early.

The graphics API is not chosen. The candidates are Vulkan and Direct3D 12; OpenGL is not one.
Both candidates, and Metal, use a clip-space depth range of [0, 1]. They differ in the
clip-space Y direction and the framebuffer origin.

## Decision

- **Right-handed** coordinates, **+Y up**, so forward is **−Z**, and a camera with no rotation
  looks down −Z. Alternatives: left-handed +Y up (Direct3D's tradition, Unity), or right- or
  left-handed +Z up (Blender, Unreal, CAD). Right-handed +Y up is GLM's default and glTF's
  convention, so neither GLM nor the most likely model format needs any conversion.
- **1 unit = 1 metre**, matching glTF and Jolt Physics.
- **Radians** in all code. Degrees only at human-facing boundaries, converted there.
- **NDC depth [0, 1]**: `GLM_FORCE_DEPTH_ZERO_TO_ONE` is added to the PUBLIC compile definitions
  of `real::engine`. Since OpenGL is ruled out, this holds for every remaining candidate API and
  does not have to wait for the API choice.
- Engine code calls GLM's unsuffixed projection and view functions (`glm::perspective`,
  `glm::lookAt`, …), which follow the configuration, never the explicit `RH_ZO`/`LH_NO`
  variants. The configuration in CMake is then the single source of truth.
- Clip-space Y direction, reversed-Z, and CPU-to-GPU data layout are left to the graphics-API
  decision. [ADR-0007](0007-direct3d-12-on-windows.md) chose Direct3D 12: no Y flip is needed,
  and reversed-Z is adopted with the first depth buffer. Data layout is settled with the first
  rendering code.

GLM's fixed conventions (column vectors, column-major `m[column][row]` storage, quaternion
constructor order) are documented in [`docs/math-conventions.md`](../math-conventions.md); they
are facts of the library, not decisions.

## Consequences

- `tests/math_conventions_tests.cpp` pins each convention; a `static_assert` checks that GLM's
  clip control is right-handed with [0, 1] depth. Adding `GLM_FORCE_LEFT_HANDED` or removing the
  depth macro fails the build or the tests.
- `m[column][row]` indexing is the documented way to read a matrix, so GLM's `vec`, `mat`, and
  `qua` are excluded from clang-tidy's `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access`
  check. GLM has no checked accessor; its `operator[]` asserts the index in debug builds.
- `GLM_FORCE_XYZW_ONLY` does not apply to quaternions: under MSVC extensions (MSVC and clang-cl)
  `glm::quat` still declares its components in a union, so reading `q.w` trips clang-tidy's
  `cppcoreguidelines-pro-type-union-access`. Code that needs individual components can
  `std::bit_cast` to `std::array<float, 4>` (order `x, y, z, w`).
- Assets authored +Z up need an axis conversion when imported.
- Projections built with these settings produce [0, 1] depth; using them with an OpenGL context
  would need `glClipControl` or a different matrix.
- Reversed-Z, if the renderer adopts it, changes the projection matrices from the ones GLM's
  defaults produce. That decision updates this ADR's tests.
