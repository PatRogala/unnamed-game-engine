# ADR-0027: MikkTSpace for tangents

- Status: Accepted
- Date: 2026-12-07

## Context

A normal texture stores, for each texel, which way the surface faces relative to the triangle it
lies on: in **tangent space**, whose axes are the direction of increasing u (the tangent), the
direction up the image (the bitangent), and the vertex normal. To use it, the pixel shader needs
those axes in world space, so every vertex needs a tangent, as
[ADR-0022](0022-meshes-materials-and-textures-on-the-gpu.md) and
[ADR-0026](0026-physically-based-shading-in-physical-light-units.md) said it would.

A glTF file may store tangents in a `TANGENT` attribute; most do not. glTF asks that a viewer
then compute them with the MikkTSpace algorithm, because a normal texture is only correct with the
tangents its baker used, and the bakers in Blender, Substance and xNormal use MikkTSpace. Any other
algorithm gives slightly different tangents, which show as seams and wrong lighting along UV
edges, mirrored UVs in particular. That rules out writing our own, as `CLAUDE.md` asks anyway.
The candidates:

1. **mmikk/MikkTSpace** (vcpkg `mikktspace`). Morten Mikkelsen's reference implementation: one C
   file and one header, under a zlib-style licence (stated in the header; the port installs it as
   its copyright file). No dependencies. Its upstream has not changed since 2020, which suits a
   reference algorithm whose output must not change: the bakers depend on it staying the same. The
   port builds a static library with a CMake config package, `mikktspace::mikktspace`, with MSVC
   and clang-cl alike.
2. **Blender's C++ rewrite.** Faster, but not packaged, and part of Blender's GPL source tree.
3. **meshoptimizer or Assimp's tangent generation.** Not MikkTSpace, so not what glTF asks for.

## Decision

- **`real::asset` generates tangents with `mikktspace`** from vcpkg, linked PRIVATE to the engine
  and used only in `src/asset/model.cpp`, like fastgltf.
- **A vertex's tangent is a `glm::vec4`:** xyz the tangent in local space, w the bitangent's sign,
  +1 or −1, as glTF stores it. The bitangent is `cross(normal, tangent.xyz) × w` and points up the
  image: towards decreasing v, since glTF's v runs down the image. The vertex is 48 bytes.
- **When a file has `TANGENT`, it is used.** Otherwise, a primitive whose material has a normal
  texture gets MikkTSpace tangents, and any other primitive a tangent that is merely perpendicular
  to its normal, since nothing reads it beyond keeping the shader free of a branch.
- **MikkTSpace is given (u, 1 − v).** Its bitangent follows its second texture coordinate, so
  flipping v makes the bitangent point up the image, as a normal texture's +Y (green) does.
- **A vertex that MikkTSpace gives different tangents on different triangles is split,** one copy
  per tangent; vertices whose triangles agree stay shared.
- **Normal textures are linear** (`ColorEncoding::Linear`), so their mips are averaged as numbers,
  the open question [ADR-0024](0024-stb-image-for-decoding-images.md) left for normal maps. An
  averaged normal is shorter than one unit; the shader normalises it again.

## Considered options

- **Generating tangents in the pixel shader from screen-space derivatives.** No vertex data and no
  dependency, but it is not MikkTSpace, so baked normal textures shade wrongly, worst along UV seams
  and in mirrored halves.
- **Generating tangents for every primitive.** Costs import time for meshes that do not use them.
- **Storing the bitangent instead of its sign.** Twelve more bytes per vertex for what a cross
  product gives.

## Consequences

- vcpkg gains `mikktspace`, which has no dependencies.
- `asset::Vertex` and `render::Vertex` gain `glm::vec4 tangent` and grow from 32 to 48 bytes.
- Meshes with mirrored UVs keep more vertices than the file has, where the two halves meet.
- Tangent generation is unit-tested without a GPU; the shader's use of it is tested on the GPU.
