# ADR-0017: Depth buffer with reversed-Z

- Status: Accepted
- Date: 2026-12-06

## Context

The renderer drew drawables in order, later ones over earlier ones, with no depth buffer
([ADR-0014](0014-camera-and-transforms-on-the-gpu.md)). That was enough for one convex cube, but a
camera moving among several objects (#18) sees them overlap in every order, and the painter's
order of the frame description is not the order of their distance. [ADR-0006](0006-math-conventions.md)
and [`docs/math-conventions.md`](../math-conventions.md) already chose reversed-Z for the first
depth buffer, and ADR-0014 chose the infinite projection with it in mind.

A depth buffer keeps, for each pixel, the depth of the nearest surface drawn there so far. A new
pixel is drawn only if the depth test says it is nearer. With a standard [0, 1] projection most of
a float's precision is spent right next to the near plane, where floats are densest near 0, and
distant surfaces fight over the same few values. Reversed-Z maps the near plane to 1 and the
distance to 0, so the float's dense values near 0 meet the projection's sparse ones far away, and
the two roughly cancel out.

## Decision

- **One `D32_FLOAT` depth buffer per renderer**, the size of the swap chain's buffers, created with
  the swap chain and recreated when it resizes. Frames in flight share it: the one queue runs them
  one after another. It is created in the depth-write layout and never leaves it, so it needs no
  barriers, and it denies shader access, which lets the driver compress it.
- **The projection is reversed.** `clipFromView` replaces GLM's clip-space z by w − z, which turns
  NDC depth d into 1 − d. Applied to `glm::infinitePerspective`, the near plane maps to depth 1 and
  a point at distance d to `near / d`, which approaches 0 and never reaches it. GLM's unsuffixed
  function stays the source of the projection, so its clip-control configuration still applies.
  `Camera` and the rest of the application-facing API do not change.
- **The depth test is `GREATER`, and the depth is cleared to 0 every frame**, the depth of a point
  infinitely far away. The buffer is created with 0 as its optimized clear value.
- **Same depth, first drawn stays.** With `GREATER`, a pixel at exactly the depth already there is
  not drawn, so of two coplanar triangles the earlier one shows. `FrameDesc::drawables` documents
  this instead of the earlier painter's order.

## Considered options

- **`GREATER_EQUAL`.** Keeps the painter's order for coplanar geometry, but writes every equal-depth
  pixel twice and makes decals and overlays depend on submission order by accident. An explicit
  depth bias or a separate pass is the honest tool when that is wanted.
- **A standard (unreversed) depth range.** Simpler to picture, but throws away the precision that
  makes the infinite far plane of ADR-0014 cost nothing.
- **`D24_UNORM_S8_UINT`.** A stencil buffer comes with it, but nothing needs stencil yet, and
  reversed-Z needs a float format for its precision gain.
- **A depth buffer per frame in flight.** Only needed if frames ran on the GPU at the same time;
  one queue runs them in order.
- **Writing the reversed matrix out by hand.** Equivalent, but it would stop following GLM's
  clip-control configuration.

## Consequences

- Drawables can be submitted in any order and still overlap correctly; a GPU test draws two
  overlapping drawables in both orders.
- A test or application that relied on later coplanar triangles covering earlier ones has to place
  them apart in depth.
- The tool UI draws without a depth buffer, over everything, as before.
- `docs/math-conventions.md` lists reversed-Z in its summary and describes it under *Projection and
  depth*; `tests/render_camera_tests.cpp` checks the near plane at 1, depth decreasing towards 0,
  and clipping nearer than the near plane.
- The resize path, which recreates the depth buffer, has no automated test: the platform cannot
  resize a window from a test yet. The debug layer reports a depth buffer whose size differs from
  the render target's.
