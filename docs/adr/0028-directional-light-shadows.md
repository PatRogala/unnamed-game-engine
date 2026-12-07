# ADR-0028: Directional light shadows

- Status: Accepted
- Date: 2026-12-07

## Context

[ADR-0026](0026-physically-based-shading-in-physical-light-units.md) shades glTF materials in
physical light units, with a directional light of about 100 000 lux. Nothing blocks that light, so
every surface facing it is lit, models seem to float above the ground, and the shape of a scene is
hard to read. Shadows from the directional light are the largest visible gap left. They also bring
the renderer's first pass that draws the scene into an image other than the camera's, which later
work such as image-based lighting builds on.

The terms **shadow map**, **cascade**, **shadow distance** and **shadow acne** are defined in
`CONTEXT.md`.

## Decision

- **Only the directional light casts shadows,** and every drawable casts and receives them.
  Ambient light is never shadowed; the material's occlusion texture remains what darkens it.
- **Shadow maps** are `D32_FLOAT` depth images drawn from the light with an orthographic
  projection, in **reversed-Z** like the camera's depth buffer
  ([ADR-0017](0017-depth-buffer-with-reversed-z.md)). An orthographic projection's depth is evenly
  spaced, so reversed-Z gains no precision here; it is kept so that every depth comparison in the
  renderer runs the same way. Their resolution is set when the renderer is created (2048 × 2048 by
  default), since changing it means allocating new images.
- **Four cascades** reach out to the shadow distance, in one texture array. The split distances
  blend evenly spaced and logarithmically spaced splits. Each pixel uses the nearest cascade that
  covers it; there is no blending across a cascade's edge.
- **Stable fitting:** each cascade's shadow map is fitted around a bounding sphere of its slice of
  the view, so its size does not change as the camera turns, and its position is snapped to whole
  texels, so shadow edges do not crawl as the camera moves.
- **Soft edges:** a 3 × 3 grid of hardware comparison samples (percentage-closer filtering) whose
  spacing the application can widen.
- **Shadow acne** is avoided with both a slope-scaled depth bias in the shadow pass and a normal
  offset, which moves the point looked up along the surface's normal by about one texel.
- **The application controls shadows per frame:** `FrameDesc` gains the shadow settings (on or off,
  shadow distance, biases, filter width), any of which may change on any frame, as tone mapping and
  vsync may.
- **Built in steps:** one shadow map fitted to the view first, then bias and filtering, then
  cascades, so that each step can be checked on its own.

## Considered options

- **One shadow map for the whole view, without cascades.** Simplest, but either blurry near the
  camera or short in reach. It is kept as the first step instead.
- **Fitting each cascade tightly to its slice of the view.** Uses more of the shadow map's texels,
  but the fitted size changes as the camera turns, and shadow edges shimmer.
- **Contact-hardening soft shadows (PCSS).** Softer shadows further from what casts them, at the
  cost of a search per pixel. Later, once plain filtering has been seen to fall short.
- **Variance or moment shadow maps.** Filterable like ordinary textures, but they leak light where
  shadows overlap, and need their own tuning.
- **Standard depth for shadow maps.** Equally precise for an orthographic projection, but it would
  make the shadow comparison the opposite of every other depth comparison in the renderer.
- **A per-drawable "casts shadows" flag.** No drawable needs one yet; it can be added when one does,
  such as a sky dome or a tool-UI gizmo.

## Consequences

- Every frame gains a depth pass per cascade, drawing every drawable from the light, before the
  scene is drawn. GPU time includes it.
- The shadow map's matrix does not fit in the root signature beside the draw constants, which use
  45 of its 64 values, so the frame's constants move out of root constants into a small constant
  buffer, one per frame in flight, that the root signature points to.
- The depth bias is part of the shadow pass's pipeline state, so a frame whose bias differs from
  the previous one's recreates that pipeline, after waiting for the GPU to finish the frames that
  may still use the old one. Frames whose bias stays the same pay nothing.
- The renderer keeps a four-layer shadow map array for as long as it lives (64 MiB at 2048 × 2048).
- The lighting formula in `FrameDesc` multiplies the directional light's term by how much of the
  light reaches the point; GPU tests of shading without shadows turn shadows off or keep nothing
  between the surface and the light.
- The sandbox gains a ground plane, a sun direction control, shadow settings and a toggle that
  tints each cascade.
- Shadows from point and spot lights, shadowed ambient light, screen-space ambient occlusion and
  alpha-tested shadows are left for later.
