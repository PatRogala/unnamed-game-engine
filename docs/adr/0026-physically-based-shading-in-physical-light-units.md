# ADR-0026: Physically based shading in physical light units

- Status: Accepted
- Date: 2026-12-06

## Context

[ADR-0025](0025-one-directional-light-with-lambert-shading.md) lights the scene with Lambert diffuse
and a constant ambient colour, written straight to the low dynamic range back buffer. It was chosen
to see a model's shape and check its normals, and it said physically based shading would replace it
in its own milestone. glTF materials are authored for metallic-roughness shading: without a
specular term metals look dark and nothing has a highlight, and without high dynamic range light
clips at 1.

Research before this decision found that the diffuse term is not where the image falls short. Epic
compared Burley's diffuse with Lambert for Unreal Engine 4 and kept Lambert; the newer rough diffuse
models, such as EON (Portsmouth, Kutz and Hill, JCGT 2025, the diffuse model of OpenPBR), change
mostly very rough matte surfaces. What is missing is specular, high dynamic range with tone
mapping, and ambient light with some direction to it. The terms **exposure**, **ambient light**
and **tone mapping** are defined in `CONTEXT.md`.

## Decision

- **glTF metallic-roughness shading:** GGX distribution, height-correlated Smith visibility and
  Schlick Fresnel for specular, Lambert (`baseColour / π`) for diffuse, combined as glTF 2.0
  Appendix B describes. The diffuse term is its own function, so another model can be compared
  against it later without touching the rest.
- **Light is in physical units.** A directional light's strength is illuminance in lux (a clear
  sun is about 100 000 lux); ambient light's sky and ground colours are luminance in nits. The
  shading equations keep the 1/π of the BRDF, so no light carries a hidden factor of π.
- **Exposure belongs to the camera,** as one EV100 value. The sandbox sets it with a slider whose
  default suits a sunny day. Aperture, shutter and ISO controls, and automatic exposure, are later
  additions on top of the same value.
- **Pre-exposure:** the lighting shader multiplies its result by the camera's exposure before
  writing it, so the values stored stay small. Sunlight in lux would otherwise overflow 16-bit
  floats, whose largest value is 65 504.
- **The scene is drawn into a high dynamic range target,** `R16G16B16A16_FLOAT`, then a full-screen
  pass tone maps it into the sRGB back buffer.
- **Khronos PBR Neutral is the default tone mapper.** It keeps colours as authored up to a
  threshold and compresses only the highlights, which is what checking assets needs. AgX can be
  selected instead to compare, and a "none" setting clips at 1 as before, so GPU tests can check
  shading against a formula.
- **Ambient light is a hemisphere:** a sky luminance for surfaces facing up and a ground luminance
  for surfaces facing down, blended by the normal, lighting both diffuse and, roughly, specular.
  It replaces ADR-0025's constant ambient colour. Image-based lighting is its own later milestone.
- **Materials gain glTF's other inputs:** metallic and roughness factors and their texture,
  emissive, occlusion and normal textures. Normal maps need tangents, generated at import with
  MikkTSpace when a file has none, as glTF requires.

## Considered options

- **A better diffuse term (Burley, Hammon, Chan, EON) with no other change.** Needs roughness, which
  materials do not have, for a difference that is hard to see without specular.
- **Blinn-Phong specular in the current low dynamic range path.** Cheap, but its highlights clip
  and none of its tuning carries over to metallic-roughness materials.
- **Relative light units** (strength as a plain multiplier). Simpler with one light, but moving to
  physical units later would change every light value and the exposure model at once.
- **Physical camera controls or automatic exposure now.** Both compute the same EV100; a single
  value is enough until there are scenes with very different brightness.
- **ACES (fitted curves) as the tone mapper.** A familiar game look, but known to shift hues and
  over-saturate bright colours. AgX covers the film-like look better.
- **`R11G11B10_FLOAT` for the high dynamic range target.** Half the memory, but no alpha and less
  precision, for a saving nothing has measured a need for.
- **Image-based lighting now.** Makes metals reflect their surroundings, but needs an HDR image
  loader, prefiltered environment maps, an irradiance term and a BRDF lookup table: as much work as
  the rest of this decision.

## Consequences

- ADR-0025's shading is replaced; its directional light stays, now in lux.
- Every frame gains a second pass and a high dynamic range target the size of the back buffer.
- GPU tests check shading with tone mapping set to "none" and a known exposure.
- The vertex gains a tangent, and `real::asset` gains a dependency on MikkTSpace.
- The sandbox's lighting panel works in lux and nits, with presets such as noon and overcast, and
  gains exposure and tone mapper controls.
