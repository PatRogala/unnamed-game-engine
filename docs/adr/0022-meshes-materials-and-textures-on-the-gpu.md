# ADR-0022: Meshes, materials and textures on the GPU

- Status: Accepted
- Date: 2026-12-06

## Context

The renderer copies every drawable's triangles to an upload heap every frame
([ADR-0013](0013-drawing-the-first-triangle.md), [ADR-0014](0014-camera-and-transforms-on-the-gpu.md)).
Both ADRs said a mesh resource that lives across frames replaces this "when there is a mesh to
load". The next milestone, "See a real model", loads glTF models, so that time has come. Lighting
([ADR-0025](0025-one-directional-light-with-lambert-shading.md)) needs normals, and textures need
texture coordinates, which the current vertex (position and colour) does not have. The terms
**mesh**, **material**, **texture** and **drawable** are defined in `CONTEXT.md`.

ADR-0013 rejected a public mesh resource because of its lifetime rules: a mesh destroyed while the
GPU still reads it, and a mesh outliving its renderer. This ADR settles them.

## Decision

- **A mesh is a move-only RAII object the application owns.** `Renderer::createMesh(vertices,
  indices)` returns `std::expected<render::Mesh, render::Error>`. Destroying a `Mesh` hands its GPU
  memory back to the renderer, which frees it only once every frame in flight that may use it has
  finished, so destroying a mesh right after drawing it is safe. A mesh must not outlive the
  renderer that made it: destroying a renderer while meshes or textures it made still exist is a
  programmer error and fails an assertion.
- **Creating a mesh waits for its upload.** The data goes through an upload buffer to GPU memory
  on the direct queue, and `createMesh` returns once the copy has finished. Uploads happen while
  loading, not per frame, so the wait is acceptable. A separate copy queue comes only if loading
  is measured to be slow.
- **One vertex layout for every mesh:** `Vertex { glm::vec3 position; glm::vec3 normal; glm::vec2
  uv; }`, 32 bytes, tightly packed in a structured buffer, with `static_assert`s pinning it as
  ADR-0013 does. The vertex colour goes; a material's base colour replaces it. Tangents are added
  with normal mapping, not before. The vertex shader still reads its vertices itself, so changing
  the layout later touches no input layout.
- **Indices are always `std::uint32_t`**, bound with `IASetIndexBuffer` and drawn with
  `DrawIndexedInstanced`. `SV_VertexID` is then the index value, which the shader uses to read the
  vertex. Smaller index types from a file are widened on import.
- **A drawable names a mesh instead of holding triangles.** `Drawable { const Mesh* mesh;
  Material material; glm::mat4 transform; }`. The mesh is borrowed only until `renderFrame()` or
  `captureFrame()` returns, like the drawables span. A drawable without a mesh draws nothing.
  `Triangle` and the per-frame triangle upload are removed: there is one draw path. Immediate
  per-frame geometry, such as debug lines, is a separate feature when something needs it.
- **A material is a plain value:** `Material { glm::vec4 baseColor{1, 1, 1, 1}; const Texture*
  baseColorTexture = nullptr; }`. The base colour is linear, like every other colour the renderer
  takes. The texture, when there is one, multiplies it. Without one the renderer samples a 1×1
  white texture it owns, so the shader has no branch.
- **A texture is a move-only RAII object, like a mesh.** `Renderer::createTexture(TextureDesc)`
  takes the pixel size and every mip level as RGBA8 bytes, the largest first, and returns
  `std::expected<render::Texture, render::Error>`. It has the same upload and lifetime rules as a
  mesh. `render` does not depend on `real::asset`; the application passes decoded images on.
- **Base colour textures are sRGB.** They are created as `R8G8B8A8_UNORM_SRGB`, so the sampler
  returns linear colour, as the back buffer's sRGB view expects
  ([ADR-0011](0011-presenting-to-the-window.md)).
- **One fixed sampler:** linear filtering between texels and mip levels, 8× anisotropic, repeat
  wrapping, declared as a static sampler in the root signature. A texture's own filter and wrap
  settings are not represented.
- **Meshes and textures are found by descriptor index**, as the frame's vertex buffer is now
  ([ADR-0007](0007-direct3d-12-on-windows.md)): each gets a shader resource view in the
  shader-visible heap when it is created, and frees it when the GPU is done with it.

## Considered options

- **Handles (`MeshId`) the application destroys explicitly.** No hidden pointer back to the
  renderer, but forgetting to destroy is a leak and destroying twice is a bug, which RAII rules out.
- **Uploading on a copy queue without waiting.** Lets loading overlap rendering, but needs a fence
  per upload and a "not ready yet" state in every draw. Nothing is slow enough yet to justify it.
- **Keeping triangle drawables next to mesh drawables.** Two draw paths to maintain and test for
  a test scene that is easily made of meshes.
- **A vertex layout per mesh.** Needed for skinning or extra UV sets; until then it only adds a
  description that every mesh has the same value in.
- **Including tangents now.** Twelve more bytes per corner, and import code to compute them, for a
  feature (normal mapping) that is not part of this milestone.
- **16-bit indices where they fit.** Saves memory that is not scarce at this scale, at the cost of
  two index paths.
- **Following each glTF sampler with a table of static samplers.** The sample assets all use
  repeat and linear; it is added when an asset needs clamping.

## Consequences

- The sandbox's cube and test scene become meshes, with normals the sandbox computes.
- The GPU tests that place triangles through a camera make small meshes instead.
- A mesh or texture in use by an in-flight frame stays alive inside the renderer after the
  application drops it; memory comes back a frame or two later, never sooner.
- Every draw costs one root-constant update and one indexed draw; there is no instancing or
  batching yet.
- ADR-0013's per-frame vertex upload and ADR-0014's `Drawable::triangles` are superseded.
