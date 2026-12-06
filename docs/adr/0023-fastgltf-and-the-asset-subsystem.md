# ADR-0023: fastgltf and the asset subsystem

- Status: Accepted
- Date: 2026-12-06

## Context

The engine needs to load **models** (see `CONTEXT.md`) from files. glTF 2.0 is the format to start
with: it is an open standard, its axes and units already match the engine's
([`docs/math-conventions.md`](../math-conventions.md)), and it is what most tools export for
real-time use. `CLAUDE.md` asks for a maintained library rather than a custom parser. The
candidates:

1. **fastgltf.** A C++17 glTF 2.0 loader, MIT-licensed, actively maintained, in vcpkg. It parses
   with simdjson (Apache-2.0), its only dependency, and has accessor helpers that read typed
   elements with the stride, normalisation and sparse rules of the spec applied. Its API uses
   `std::variant` and `std::expected`-like results, close to the engine's own style.
2. **cgltf.** A single-header C library with no dependencies, mature and widely used. Accessor
   reading is more manual, and its C API needs wrapping in RAII.
3. **Assimp.** Imports dozens of formats into one scene structure. Large, slow to build, and its
   generic structure loses glTF-specific detail. Only glTF is needed.

Where the importer lives matters as much as which library it uses. If the renderer loaded files,
the parser and image decoder would sit inside the subsystem that owns the GPU, and importing could
only be tested with a GPU.

## Decision

- **fastgltf from vcpkg** reads `.gltf` (with external `.bin` and image files, resolved relative to
  the `.gltf` file's folder) and `.glb` files.
- **A new `real::asset` subsystem** owns importing. It depends on `io` and GLM, never on `render`
  or `platform`, and turns files into plain CPU-side data. The application hands that data to the
  renderer. It has its own `asset::Error` and log category, like every subsystem
  ([ADR-0004](0004-subsystem-error-enums.md)), and restates `io` errors in its own terms.
- **`asset::loadModel(path)` returns a `Model`:** its meshes, the materials they use, the images
  those materials reference, and a flat list of placements, each a mesh and its transform relative
  to the model's origin.
  - Each glTF *primitive* becomes one of the model's meshes, with one material. A glTF mesh with
    several primitives becomes several meshes.
  - The node tree is flattened: each placement's transform is the product of its node's
    transforms from the root down. There is no scene graph until there are scenes to edit.
  - Meshes carry their own vertex type, laid out like `render::Vertex` (position, normal, uv), so
    `asset` does not depend on `render`. The application copies one into the other.
- **What is supported, what fails, and what only warns.** Geometry the engine cannot draw
  correctly fails the load; features the engine simply does not have yet are skipped with one
  warning per model.
  - Fails with an `asset::Error`: the file is missing or unreadable, not valid glTF, a primitive
    has no positions, an index is out of range, or a buffer or image cannot be read.
  - Filled in: missing normals become flat normals, as the glTF specification asks; missing
    texture coordinates become (0, 0).
  - Skipped with a warning: primitives that are not triangle lists, skins and morph targets (the
    mesh is drawn in its rest pose), cameras, lights, animations, and every material property but
    the base colour factor and base colour texture. Alpha modes other than opaque are drawn opaque.
- **Images referenced by materials are decoded on load**, with the image decoder of
  [ADR-0024](0024-stb-image-for-decoding-images.md), from a file, a buffer view, or a data URI.

## Considered options

- **cgltf.** No transitive dependency at all, but more hand-written accessor code, which is where
  importers usually go wrong.
- **Assimp.** Breadth the engine does not need, at a high build and maintenance cost.
- **Loading inside the renderer.** Fewer types, but couples parsing to the GPU and makes import
  untestable without one.
- **Keeping the node tree.** Faithful to the file, but it would be a scene graph designed before
  there is a scene.
- **Failing on any unsupported feature.** Would reject most real models, which nearly all use
  metallic-roughness textures.

## Consequences

- vcpkg gains `fastgltf` and, through it, `simdjson` and `simdutf`.
- The importer is unit-tested with Catch2 against small sample files, without a GPU.
- `asset::Vertex` and `render::Vertex` must stay in step; a test or `static_assert` in the code
  that copies between them says so.
- Supporting more of glTF (PBR material properties, alpha mask, skins) is a change to this
  subsystem's warning list, not to its shape.
