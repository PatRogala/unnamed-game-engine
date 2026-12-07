# ADR-0030: Cut-out and transparent materials

- Status: Accepted
- Date: 2026-12-07

## Context

Every surface is drawn opaque and from the front only. `loadModel()` notes glTF's `MASK` and
`BLEND` alpha modes and its double-sided materials as omissions, and `render::Material` keeps the
base colour's alpha "for later". Many glTF assets depend on them: foliage, fences and chain-link
are cut out of rectangles and seen from both sides; glass, visors and decals let what is behind
them show through. The shadow milestone ([ADR-0028](0028-directional-light-shadows.md)) also left
alpha-tested shadows for later, so a cut-out leaf would cast a solid square.

The terms **coverage**, **cut-out**, **transparent**, **double-sided** and **front face** are
defined in `CONTEXT.md`.

## Decision

- **Three alpha modes, named in the engine's words:** `render::Material` and `asset::Material`
  gain `AlphaMode alphaMode` (`Opaque`, `Cutout`, `Transparent`), `float alphaCutoff = 0.5` and
  `bool doubleSided = false`, with glTF's defaults. Only the importer uses glTF's names `MASK` and
  `BLEND`. Coverage is the base colour's alpha times the base colour texture's alpha.
- **Double-sided** materials are drawn without culling; a back face is shaded with its normal
  (and tangent frame) flipped, using `SV_IsFrontFace`. The shadow pass culls the same way.
- **Cut-out** materials discard pixels whose coverage is below the cutoff. They write depth, need
  no sorting, and cast shadows in their cut shape: the shadow pass gains a pixel shader for them
  that samples the base colour's alpha and discards below the cutoff.
- **Separate shader variants for cut-outs.** A pixel shader that may `discard` stops the GPU
  testing depth before shading, so opaque surfaces keep a variant without `discard`, compiled from
  the same `mesh.hlsl` with a define. Pipelines become a small fixed table: {opaque, cut-out} ×
  {cull back, cull none} for the scene and for the shadow pass, and transparent × {cull back,
  cull front}.
- **Transparent** materials are blended over what is behind them by coverage, as glTF defines it:
  `result = lit × α + behind × (1 − α)` on the HDR target. Highlights and emission fade with
  coverage too. They test depth but do not write it.
- **The renderer sorts transparent drawables,** farthest first, by the view-space depth of the
  centre of their mesh's local bounds, moved into world space by the drawable's transform. A mesh
  computes its bounds when it is created. The application submits drawables in any order.
  Triangles within one mesh are not sorted.
- **Double-sided transparent drawables are drawn twice:** back faces first (culling front faces),
  then front faces, so a convex shape's far side never covers its near side.
- **Frame order:** shadow pass (opaque and cut-out only) → opaque and cut-out drawables →
  environment background → transparent drawables, farthest first → tone mapping → tool UI.
- **Transparent surfaces cast no shadows,** and every alpha mode receives them.
- **The sandbox** gains alpha mode, cutoff and double-sided controls on the cube material panel,
  and two Khronos sample assets, `AlphaBlendModeTest.glb` and `CompareAlphaCoverage.glb`,
  loaded from the command line. No model picker. (`TextureTransparencyTest.glb`, first named here,
  is in neither of Khronos's sample repositories; `CompareAlphaCoverage.glb` shows coverage from a
  texture's alpha in all three modes instead.)
- **Built in steps:** import the new material properties, then double-sided, then cut-out, then
  transparent, so each can be checked on its own.

## Considered options

- **glTF's names (`Mask`, `Blend`) in the engine's API.** Familiar to anyone who knows glTF, but
  they name techniques rather than what a surface is; the importer is the only place they belong.
- **One pixel shader with a runtime branch on the alpha mode.** Fewer pipelines, but every opaque
  pixel would lose early depth testing to a `discard` it never takes.
- **The application sorts transparent drawables.** The renderer already knows the camera; making
  every application sort would repeat the same code everywhere.
- **Order-independent transparency (weighted blended).** No sorting, and intersecting transparent
  surfaces blend plausibly, but it is approximate and costs an extra target and a composite pass.
  Later, if sorting by drawable is seen to fall short.
- **One draw with no culling for double-sided transparent drawables.** Simpler, but the far side
  shows through the near side wherever its triangles happen to come later.
- **Glass-like blending that keeps highlights whole.** Closer to real glass, but it is not what
  glTF's `BLEND` means; real glass belongs to `KHR_materials_transmission`.
- **Transparent surfaces casting solid or cut-out shadows.** A pane of glass casting a solid
  shadow looks worse than one casting none; coloured or partial shadows need more than one shadow
  map can store.
- **Coverage-preserving mip generation for cut-outs.** Averaged mips thin cut-outs in the
  distance, but the cutoff belongs to the material while mips are made in `asset` before materials
  are known, and no scene yet shows the problem. Later, once one does.

## Consequences

- The importer stops noting alpha modes and double-sided materials as omissions.
- `Mesh` holds the centre of its local bounds.
- The renderer keeps about ten pipeline objects for drawables instead of two. The shadow pass's
  depth bias is part of each shadow pipeline, so a changed bias recreates both shadow variants.
- Cut-outs add a texture sample and a `discard` to their pixels in the shadow pass and the scene
  pass; GPU time is noted with and without them.
- Transparent drawables crossing one another, or a concave transparent mesh seen at some angles,
  are drawn in the wrong order; this is the accepted limit of sorting by drawable.
- Order-independent transparency, transmission and refraction, coverage-preserving mips,
  alpha-to-coverage (which needs multisampling), coloured shadows through transparent surfaces,
  per-texture samplers and a model picker are left for later.
