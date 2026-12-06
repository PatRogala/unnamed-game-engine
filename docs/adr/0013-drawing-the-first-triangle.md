# ADR-0013: Drawing the first triangle

- Status: Accepted; frame description and clip-space vertices superseded by
  [ADR-0014](0014-camera-and-transforms-on-the-gpu.md); per-frame vertex upload superseded by
  [ADR-0022](0022-meshes-materials-and-textures-on-the-gpu.md)
- Date: 2026-12-06

## Context

The renderer can clear and present a frame ([ADR-0011](0011-presenting-to-the-window.md)), but
draws nothing. Drawing a triangle needs the first buffers, shaders, root signature and pipeline
state, and a way for the application to say what to draw. [ADR-0007](0007-direct3d-12-on-windows.md)
already chose bindless resources, HLSL compiled by DXC at build time, and Enhanced Barriers, but
not how vertices reach a shader, where compiled shaders live, which winding is the front face, or
what the application hands the renderer. Each of these shapes every draw that follows.

## Decision

- **The application lists triangles in the frame description.** `FrameDesc::triangles` is a
  `std::span<const Triangle>`; a `Triangle` holds three `Vertex { glm::vec3 position; glm::vec4
  color; }`. Positions are in clip space with w = 1, colours are linear. The span is borrowed only
  for the `renderFrame` call: the renderer copies it before returning. The application never sees
  a buffer, pipeline or descriptor, so every GPU object stays owned by the renderer. An empty span
  records no draw.
- **Vertices are pulled bindlessly.** There is no input layout and no vertex buffer view. The
  vertex shader reads a `StructuredBuffer<Vertex>` through `ResourceDescriptorHeap[]` at
  `SV_VertexID`, with the descriptor's index passed as a root constant.
- **One global root signature, built in C++**, with `CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED` and a
  small block of root constants. Every pipeline shares it; shaders do not declare one.
- **One shader-visible CBV/SRV/UAV heap of fixed size.** Frame slot *i* owns descriptor *i*.
  There is no descriptor allocator.
- **Per-frame vertices live in an upload heap**, one persistently mapped buffer per frame slot,
  written only after that slot's fence has been reached. A buffer too small for the frame is
  replaced by one twice as large (or larger), and its descriptor is rewritten; the old buffer is
  released then, since the slot's GPU work has finished.
- **Shaders are embedded in the engine library.** DXC compiles `src/render/shaders/*.hlsl` for
  Shader Model 6.6 with HLSL 2021 into headers in the build tree, which `real` compiles in.
  Shader warnings fail the build (`-WX`); builds with assertions enabled embed debug info for
  PIX.
- **Counterclockwise is the front face, and back faces are culled**
  (`FrontCounterClockwise = TRUE`, `D3D12_CULL_MODE_BACK`). See *Front face* in `CONTEXT.md`.
- **Failures.** Serializing the root signature fails only through a bug, so it asserts.
  Creating the root signature or the pipeline state fails `Renderer::create` with the new
  `Error::PipelineCreationFailed`. Failing to allocate a vertex buffer during a frame is
  `Error::FrameFailed`.

## Considered options

- **A triangle hard-coded in the renderer.** No API change, but the clear-only tests would need a
  switch that exists only to turn it off.
- **A public mesh resource the application creates and owns.** The realistic end state, but it
  forces lifetime rules (a mesh destroyed while the GPU reads it, a mesh outliving its renderer)
  before a model importer gives it a real shape.
- **The input assembler with an input layout.** What most tutorials teach, but it would be
  replaced as soon as the bindless model of ADR-0007 is used for anything else.
- **Compiled shaders as `.cso` files next to each executable**, loaded through `real::io`. Closer
  to how assets and hot reload will work, but adds a runtime failure and another CMake step per
  executable for shaders that belong to the engine itself.
- **Direct3D's default clockwise front face.** Would mean flipping winding when importing glTF,
  which is counterclockwise and right-handed like [ADR-0006](0006-math-conventions.md).

## Consequences

- Uploading every triangle every frame does not scale to real meshes. A mesh resource with GPU
  memory that lives across frames replaces it when there is a mesh to load.
- `Vertex` is copied byte for byte into a structured buffer, which packs tightly: its C++ and
  HLSL layouts must match, and a `static_assert` on its size and offsets guards the C++ side.
- Adding textures or other resources with lifetimes other than a frame's needs a descriptor
  allocator, which changes the fixed slot-to-descriptor mapping.
- The front-face convention is added to [`docs/math-conventions.md`](../math-conventions.md)
  with a GPU test: a clockwise triangle draws nothing.
- `vcpkg.json` gains `directx-dxc`.
