# ADR-0029: Image-based lighting from an HDR environment

- Status: Accepted
- Date: 2026-12-07

## Context

[ADR-0026](0026-physically-based-shading-in-physical-light-units.md) lights glTF materials with a
directional light and a hemisphere ambient light, and leaves image-based lighting for a milestone
of its own. With only two colours to reflect, metals look flat, and smooth surfaces show nothing
of their surroundings. [ADR-0028](0028-directional-light-shadows.md) gave the renderer its first
pass into an image other than the camera's. Lighting with an image of the surroundings is now the
largest visible gap left.

The term **environment** is defined in `CONTEXT.md`.

## Decision

- **The environment comes from a captured HDR panorama:** an equirectangular Radiance `.hdr` file,
  decoded with the stb_image the engine already uses
  ([ADR-0024](0024-stb-image-for-decoding-images.md)) into a new linear float image type in the
  asset subsystem, separate from the RGBA8 `Image`. A procedural sky can later produce the same
  GPU data behind the same input.
- **Prefiltering runs on the GPU when the environment is created,** in the renderer's first
  compute shaders. Nothing is baked offline, and no new file format or tool is added.
- **What an environment holds,** all `R16G16B16A16_FLOAT` cubemaps:
  - the environment itself, 1024² per face with a full mip chain, drawn as the background and
    read by the prefiltering;
  - a specular cubemap, 256² per face with six mips, mip *i* prefiltered with GGX importance
    sampling for roughness *i* / 5, reading from the source's mips so that bright texels do not
    sparkle;
  - an irradiance cubemap, 32² per face, the cosine-weighted convolution for diffuse light.

  Sizes are fixed in code until something needs to vary them.
- **Split-sum shading:** the specular term is the prefiltered colour times a 128² `R16G16_FLOAT`
  BRDF lookup table, computed once when the renderer is created and shared by every environment.
  The hemisphere ambient light uses the same table instead of Karis's analytic fit.
- **Brightness is given in physical units.** A panorama's values are relative, so the application
  gives the illuminance in lux the environment must give a surface facing straight up. When the
  environment is created, the panorama's own upward illuminance is measured on the CPU and every
  pixel is scaled to match.
- **The panorama's sun is clamped away.** Before measuring, every pixel brighter than a luminance
  ceiling is clamped to it, which removes the sun's disc. The directional light stays the only
  sun and the only caster of shadows; the application lines the two up by rotating the
  environment.
- **The environment replaces ambient light.** `FrameDesc` gains an optional environment; a frame
  without one is lit by the hemisphere ambient light as before. The environment is never
  shadowed; the material's occlusion texture still darkens it.
- **The environment is the background.** Where no drawable covers a pixel, the environment is
  drawn into the high dynamic range target, exposed and tone mapped like the scene. The
  application may hide it while still lighting with it; frames without an environment keep the
  clear colour.
- **What may change per frame:** the environment's rotation about world +Y and whether it is drawn
  behind the scene. The illuminance and the clamp ceiling change the prefiltered data, so they
  are fixed when the environment is created.
- **Built in steps:** decoding, the lookup table, creating an environment, drawing it behind the
  scene, then lighting with it, so that the cubemaps are seen to be right before any shading
  depends on them.

## Considered options

- **A procedural sky** from the sun's direction (Preetham, Hosek-Wilkie, or a physical
  atmosphere). Always agrees with the directional light, but gives metals nothing to reflect but a
  gradient, and a physical atmosphere is a milestone of its own.
- **Prefiltering offline** with an external baker writing DDS or KTX2. Faster to load, but adds a
  tool and a container format to the asset pipeline before load time has been measured to matter.
- **Prefiltering on the CPU.** Easy to unit test, but takes seconds at useful sizes.
- **Keeping the panorama's sun,** relying on filtered importance sampling for the sparkles. The
  sun would then light the scene twice, once without shadows.
- **Finding the panorama's sun** and setting the directional light from it. Possible later, if
  lining the two up by hand proves tedious.
- **A bare brightness multiplier** instead of an illuminance target. Every panorama would need its
  own value to look equally bright.
- **Spherical harmonics for irradiance.** Smaller and cheaper to sample, but harder to inspect;
  a 32² cubemap costs about 50 KB.
- **Keeping Karis's analytic fit** instead of a lookup table. One fewer piece, but less accurate
  at grazing angles and high roughness, and the split sum is the form the rest builds on.
- **Adding the environment to the hemisphere ambient light.** Would count the sky's light twice.

## Consequences

- The renderer gains compute pipelines, used once when it is created (the lookup table) and once
  per environment created. Creating an environment takes GPU time, measured in its PR, but no
  frame pays for it.
- Each environment keeps about 68 MiB of cubemaps on the GPU, 64 MiB of it the 1024² source with
  its mips, for as long as the application keeps it.
- The asset subsystem decodes `.hdr` files as well as PNG and JPEG; EXR is not supported.
- The lighting formula in `FrameDesc` gains the environment's diffuse and specular terms; GPU
  tests use small synthetic panoramas made in code, such as a uniform colour, whose lighting is
  known exactly.
- `assets/` gains two CC0 panoramas, a sunny sky and an indoor scene, for the sandbox.
- The sandbox gains an environment picker, a rotation, a background toggle, and the illuminance
  and clamp ceiling.
- Local reflection probes, specular occlusion, multi-scatter energy compensation, automatic
  exposure and loading environments in the background are left for later.
