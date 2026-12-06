# ADR-0025: One directional light with Lambert shading

- Status: Accepted; its shading is to be replaced by
  [ADR-0026](0026-physically-based-shading-in-physical-light-units.md)
- Date: 2026-12-06

## Context

Everything the renderer draws is unlit: each pixel is its vertex colour. A loaded model without
lighting is a flat silhouette, and wrong normals or transforms go unnoticed. glTF materials are
authored for physically based, metallic-roughness shading, which needs much more than this
milestone has: high dynamic range output, tone mapping, image-based lighting, and colour pipeline
decisions none of which are made yet. The goal now is to see a real model with its shape and its
base colour, and to be able to check that normals are right.

## Decision

- **One directional light** (see `CONTEXT.md`) per frame, described in `FrameDesc`: the world-space
  direction the light travels, and its linear colour multiplied by its strength. The default points
  down and slightly forward with white light, so a frame that sets nothing is still lit.
- **A constant ambient colour** in `FrameDesc`, linear, lights the sides the light does not reach,
  so they are dark but not black.
- **Lambert diffuse:** each pixel's colour is `baseColour × (ambient + lightColour × max(0, N·L))`,
  with `N` the interpolated normal in world space, renormalised per pixel, and `L` pointing towards
  the light. There is no specular term.
- **Normals are transformed by the inverse transpose of the transform's upper 3×3**, computed on
  the CPU per drawable and passed with the draw constants, so non-uniform scale keeps normals
  perpendicular to their surfaces.
- **Lighting happens in world space,** so the light's direction is independent of the camera.
- **Output stays low dynamic range:** the result is written to the sRGB back buffer and clips at 1,
  as today.

## Considered options

- **glTF metallic-roughness PBR now.** Models would look as authored, but only with HDR, tone
  mapping and environment lighting, each a design of its own. It is its own milestone.
- **Hemisphere ambient** (a sky and a ground colour blended by the normal). Gives unlit sides more
  shape for one more colour; cheap to add later if the constant ambient looks too flat.
- **Several lights, or point lights.** Needs a light list and a decision on how lights reach the
  shader; nothing needs more than one light yet.
- **Lighting in view space.** Saves nothing in a forward renderer with one light, and the light's
  direction would then depend on the camera.

## Consequences

- The draw constants grow by the normal matrix; the light and ambient colour are per frame, not
  per draw.
- The sandbox shows a panel to change the light's direction, colour and strength, and the ambient
  colour, so normals can be checked by eye.
- GPU tests can check lighting by rendering a quad facing the light and one facing away, and
  comparing their pixels to the formula.
- When PBR arrives, this shading is replaced, not extended; `FrameDesc`'s light stays.
