# ADR-0024: stb_image for decoding images

- Status: Accepted
- Date: 2026-12-06

## Context

glTF base colour textures are PNG or JPEG files, or PNG and JPEG bytes inside a `.glb`
([ADR-0023](0023-fastgltf-and-the-asset-subsystem.md)). A **texture** (see `CONTEXT.md`) also needs
its smaller copies, its mip levels, which glTF files do not carry. The candidates:

1. **stb_image and stb_image_resize2** (vcpkg `stb`). Public-domain/MIT single-file libraries,
   ubiquitous in games. stb_image decodes PNG and JPEG (and more) from memory; stb_image_resize2
   resizes with good filters and can treat 8-bit data as sRGB, filtering in linear light.
2. **Windows Imaging Component.** Built into Windows, no dependency, but a COM API, and it would
   bring Windows headers into `real::asset`, which has no reason to be platform-specific.
3. **DirectXTex.** Also reads DDS, compresses to BCn and generates mips. Much more than loading a
   PNG needs; it fits a later asset-cooking step.

## Decision

- **`asset::decodeImage(bytes)` and `asset::loadImage(path)`** use stb_image to decode PNG and JPEG
  to 8-bit RGBA, whatever channels the file has.
- **The full mip chain is generated on load** with stb_image_resize2, each level half the previous
  one (rounded down, at least 1), down to 1×1. Base colour data is treated as sRGB, so averaging
  happens in linear light and dark texels do not dominate.
- **The decoded image is plain data:** its pixel size and each mip level's bytes. Nothing in it is
  specific to the GPU.
- **The stb implementations are compiled in one source file of `real::asset`,** the only one that
  defines `STB_IMAGE_IMPLEMENTATION` and `STB_IMAGE_RESIZE_IMPLEMENTATION`, so stb stays out of
  every public header.
- Unsupported or corrupt data is an `asset::Error`; stb's failure reason is logged.

## Considered options

- **WIC.** No new dependency, but platform code in a subsystem that should not have any.
- **DirectXTex.** Right for compressed, pre-cooked textures later; heavy for decoding PNGs now.
- **Generating mips on the GPU.** Faster for large textures, but needs a compute shader and makes
  the result hard to unit-test. Load time is not a measured problem.
- **No mips.** Shimmering and aliasing on anything seen at a distance, which a test scene with a
  ground plane shows at once.

## Consequences

- vcpkg gains `stb`, which has no dependencies.
- Images are uncompressed RGBA8 in memory and on the GPU, with a third more for their mips. Block
  compression comes with an asset-cooking step, if memory becomes a problem.
- Decoding and mip generation are tested with Catch2 against small images generated in the test or
  committed as fixtures.
- Data that is not colour, such as normal maps, will need linear mip filtering; that is decided
  when normal maps arrive.
