# Taking and reading a GPU capture

How to record a *GPU capture* of the sandbox with [RenderDoc](https://renderdoc.org/) and what
each part of it shows. A GPU capture records every command, pipeline state and resource of one
frame so it can be replayed; a *frame capture* is only the finished pixels. Both terms are defined
in [`CONTEXT.md`](../CONTEXT.md).

RenderDoc is a developer tool, not a dependency: nothing in the engine links to it or knows about
it. If RenderDoc cannot replay something newer in the Agility SDK, use
[PIX](https://devblogs.microsoft.com/pix/) instead; the steps are similar.

## Taking a capture

Capture the **msvc-debug** build. Only builds with assertions enabled give objects their names,
run the debug layer, and embed shader debug info, which RenderDoc shows as HLSL source
([ADR-0013](adr/0013-drawing-the-first-triangle.md)). Leave `--gpu-validation` off: GPU-based
validation rewrites the shaders, so the capture would show its instrumentation instead of the
engine's own shaders.

1. Build the sandbox: `cmake --build --preset msvc-debug`.
2. Open RenderDoc (`qrenderdoc.exe`) and go to **File → Launch Application**.
3. Set **Executable Path** to `build\msvc-debug\apps\sandbox\real_sandbox.exe` and
   **Working Directory** to the folder it is in. The working directory matters: the Agility SDK
   runtime is loaded from the `D3D12\` folder next to the executable.
4. Under **Actions**, tick **Queue Capture** and leave it at `Frame 0` with `# Frames` 1:
   RenderDoc counts frames from 0, so this records the first frame. Then press **Launch**. To capture a later frame instead, press F12 while the sandbox window has focus.
5. Close the sandbox. The capture appears in RenderDoc's list of captures; double-click it to open
   it and **Save** it somewhere outside the repository. Captures are not committed: they are
   several megabytes and only replay reliably on a similar GPU and driver.

From the command line, `renderdoccmd capture -w -d <dir> <exe>` launches the sandbox with RenderDoc
injected; press F12 in its window to capture.

Under RenderDoc the renderer logs one warning that is expected and harmless:

```text
[render] [warning] DRED is not available: 0x80004002 (No such interface supported)
```

RenderDoc wraps the Direct3D 12 device and does not offer DRED (the crash breadcrumbs the
renderer turns on in debug builds). Validation is unaffected: the debug layer still runs and still
fails an assertion on any warning ([ADR-0012](adr/0012-validation-warnings-fail.md)).

## Event Browser: what the frame does

The **Event Browser** lists the captured frame in the order the GPU receives it. Each entry has an
event ID (EID). Its default filter, `$action()`, shows only *actions*: the events that do work on
the GPU, such as a clear, a draw or a present. Selecting an action shows, in the **API Inspector**
below it, the calls recorded since the previous action, such as the barriers and the `Set…` calls
that configure a draw. Clear the filter to list every call.

The sandbox's frame, with the actions in bold:

| EID  | Command                                    | What it does                                                                                  |
|------|--------------------------------------------|-----------------------------------------------------------------------------------------------|
| 3    | **`Reset`**                                | Starts recording into the command list with this frame slot's allocator.                      |
| 4    | **`ClearRenderTargetView`**                | Fills the `hdr target` (`R16G16B16A16_FLOAT`) with transparent black, the value it was created for. An alpha of 0 marks where nothing is drawn. |
| 5    | **`ClearDepthStencilView`**                | Fills the `depth buffer` with 0, the depth of points infinitely far away (reversed-Z).        |
|      | `SetDescriptorHeaps`                       | Makes the `shader descriptors` heap the one `ResourceDescriptorHeap[]` reads in shaders.      |
|      | `SetGraphicsRootSignature`                 | Binds the `bindless root signature`.                                                          |
|      | `SetGraphicsRootConstantBufferView`        | Points the pixel shader at this frame slot's part of the `frame constants` buffer: each cascade's shadow map matrix, far end and normal offset, the way towards the light, its illuminance in lux, the ambient light's sky and ground luminances in nits, the camera's exposure, position and forward direction, and the shadow settings. |
|      | `SetPipelineState`                         | Binds the `shadow pipeline`, which has no pixel shader and whose rasterizer pushes every depth away from the light by the frame's depth bias. This and the four shadow passes below are left out of a frame with shadows off ([ADR-0028](adr/0028-directional-light-shadows.md)). |
|      | `RSSetViewports`, `RSSetScissorRects`      | Map clip space to a whole layer of the shadow map, 2048×2048 texels by default.               |
| 6    | **`ClearDepthStencilView`**                | Fills the first cascade's layer of the `shadow map` array with 0: nothing blocks the light yet. |
|      | `OMSetRenderTargets`                       | Draws into that layer alone, with no render target.                                           |
|      | **`DrawIndexedInstanced(n, 1, 0, 0, 0)`**  | **A shadow pass**: each drawable's mesh again, seen from the light, depth only. Each draw's root constants hold its cascade's `shadowClipFromWorld × transform` and its mesh's descriptor index. The clear, the render target and the draws repeat for each of the four cascades, nearest first. |
|      | `Barrier`                                  | Moves the whole `shadow map` array from `LAYOUT_DEPTH_STENCIL_WRITE` to `LAYOUT_SHADER_RESOURCE`, for the mesh pipeline's pixel shader to compare with. |
|      | `RSSetViewports`, `RSSetScissorRects`      | Map clip space to the whole target, here 1280×720 pixels.                                     |
|      | `SetPipelineState`                         | Binds the `mesh pipeline`.                                                                    |
|      | `OMSetRenderTargets`                       | Draws into the `hdr target`, with the depth buffer.                                           |
|      | `IASetPrimitiveTopology`                   | Every three indices form one triangle (`TRIANGLELIST`).                                       |
|      | `SetGraphicsRoot32BitConstants`            | Before each draw, the drawable's `clipFromLocal`, its transform, its material's values and its mesh's and textures' descriptor indices. |
|      | `IASetIndexBuffer`                         | Binds the mesh's indices, which follow its vertices in the mesh's buffer.                     |
|      | **`DrawIndexedInstanced(n, 1, 0, 0, 0)`**  | **A draw call**: the mesh's n indices, one instance. One per drawable, each after its own `SetGraphicsRoot32BitConstants` and `IASetIndexBuffer`. |
|      | `Barrier`                                  | Moves the `shadow map` back to `LAYOUT_DEPTH_STENCIL_WRITE`, ready for the next frame.        |
|      | `Barrier`                                  | Moves the `hdr target` from `LAYOUT_RENDER_TARGET` to `LAYOUT_SHADER_RESOURCE`, for the tone map pass to read. |
|      | `Barrier`                                  | Moves the back buffer from `LAYOUT_COMMON` (as presenting left it) to `LAYOUT_RENDER_TARGET`. |
|      | `SetPipelineState`, `OMSetRenderTargets`   | Binds the `tone map pipeline` and draws into the current back buffer, without a depth buffer. |
|      | `SetGraphicsRoot32BitConstants`            | Writes the clear colour, the `hdr target`'s descriptor index and the tone mapper.             |
|      | **`DrawInstanced(3, 1, 0, 0)`**            | **The tone map pass**: one triangle that covers the back buffer. Each pixel tone maps the `hdr target`'s texel, or takes the clear colour, (0.01, 0.02, 0.08, 1) in linear colour, where nothing was drawn. |
|      | `Barrier`                                  | Moves the `hdr target` back to `LAYOUT_RENDER_TARGET`, ready for the next frame.              |
|      | `Barrier`                                  | Moves the back buffer back to `LAYOUT_COMMON` so it can be presented.                         |
|      | **`Close`**                                | Ends recording; the list is submitted to the `direct queue` with `ExecuteCommandLists`.       |
|      | **`Present`**                              | Hands the back buffer to the operating system to show.                                        |

The exact EIDs depend on the capture and the number of drawables; the order does not. The tool UI
is drawn after the tone map pass, through ImGui's own root signature and pipeline
([ADR-0026](adr/0026-physically-based-shading-in-physical-light-units.md) explains the high
dynamic range target and tone mapping).

The **Timeline** at the top marks, for the resource selected (the back buffer, by default), each
event that uses it: the barriers and the draws that write to it. Select the `hdr target` to see its
clear, the scene's draws, and the tone map pass that reads it.

The barriers are Enhanced Barriers ([ADR-0007](adr/0007-direct3d-12-on-windows.md)): select one
and the **API Inspector** shows its sync, access and layout before and after.

Everything that was created before the frame (the queue, the root signature, the pipeline, the
buffers) is not in this list; RenderDoc records it separately so it can recreate it on replay.

## Pipeline State: how the draw is set up

Select a `DrawIndexedInstanced` in the Event Browser and open **Pipeline State**. It shows the state the
draw ran with, stage by stage:

- **IA (input assembler)**: no input layout and no vertex buffers. That is intended: vertices are
  *pulled* by the vertex shader rather than fed to it (ADR-0013). The topology and the index
  buffer are set: the mesh's buffer, from where its vertices end, in `R32_UINT`. The input
  assembler reads the indices and hands each one to the vertex shader as `SV_VertexID`
  ([ADR-0022](adr/0022-meshes-materials-and-textures-on-the-gpu.md)).
- **VS (vertex shader)**: `vertexMain` from `src/render/shaders/mesh.hlsl`. The root signature
  has two parameters: a block of 32-bit root constants, with the drawable's `clipFromLocal` matrix,
  its material's values and the descriptor index the shader reads its mesh's vertices through; and
  a constant buffer view of the frame's constants, which only the pixel shader reads. It has the flag
  `CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED` and no descriptor tables, which is what makes
  `ResourceDescriptorHeap[index]` legal. Because no buffer is bound through a table, RenderDoc
  lists none under the stage's resources; the buffer is found through the heap instead.
- **RS (rasterizer)**: `FillMode SOLID`, `CullMode BACK`, `FrontCounterClockwise TRUE`. This is
  the engine's front-face convention (see *Front face* in `CONTEXT.md`): a triangle whose corners
  appear clockwise on screen is culled.
- **PS (pixel shader)**: `pixelMain`, which lights the material's base colour with the frame's
  light, darkened where the `shadow map` says something blocks it, and hemisphere ambient light,
  and multiplies the result by the camera's exposure. The shadow map is read through the heap and
  compared through the root signature's second static sampler, nine times per pixel, in a 3 × 3
  grid around the point moved off its surface by the normal offset.
- **OM (output merger)**: one render target, the `hdr target` (`R16G16B16A16_FLOAT`), blending
  off, and the `depth buffer` (`D32_FLOAT`), tested with `GREATER` for reversed-Z
  ([ADR-0017](adr/0017-depth-buffer-with-reversed-z.md)).

Select the tone map pass's `DrawInstanced` instead and the pipeline is the `tone map pipeline`:
no index buffer, `CullMode NONE`, `pixelMain` from `src/render/shaders/tone_map.hlsl` reading
the `hdr target` through the heap, and no depth buffer. Its render target is the back buffer,
which is `R8G8B8A8_UNORM`, because a flip-model swap chain cannot be created with an sRGB format,
but its render target view is `R8G8B8A8_UNORM_SRGB`. The view is what encodes the shader's linear
colour as sRGB when it is written.

Stages the draw does not use (HS, DS, GS, CS) are greyed out. **Show Unused Items** and **Show
Empty Items** list what is hidden.

## Resources

The **Resource Inspector** lists the objects the frame uses, under the names the renderer gives
them with `SetName`: `direct queue`, `frame fence`, `frame command list`, the frame slot's command
allocator, the back buffer the frame drew into (for example `back buffer 2`), `back buffer views`,
`depth buffer`, `shadow map`, `frame constants`, `hdr target`, `shader descriptors`,
`bindless root signature`, `shadow pipeline`, `mesh pipeline`, `tone map pipeline`, and the buffers
of the meshes the frame draws, `mesh 0`, `mesh 1` and so on, in the order they were created. Each
mesh's `mesh N upload` buffer is gone by the time a frame is drawn: it was released once
`createMesh` had copied it. Objects the frame does not touch, such as the other back buffers, are
left out of the capture.

Some objects belong to RenderDoc itself, such as `FontTex`, `m_MeshletBuf` and
`m_ReadbackBuffer`. They are part of its overlay and replay and not the engine's.

To see a mesh's vertices, open its buffer, such as `mesh 2`, and give it the format
`float3 position; float3 normal; float2 uv;`. Each vertex is 32 bytes, packed tightly, matching
`real::render::Vertex` and the HLSL `Vertex`. The indices follow the last vertex, four bytes each;
the draw's `IASetIndexBuffer` says where they start.

## Mesh Viewer and Texture Viewer: checking the result

- **Mesh Viewer**, with a draw selected, shows **VS Output**: each index's clip-space position
  `SV_Position`, as the vertex shader produced it. The **VS Out** preview tab draws them. **VS
  Input** has only the vertex number and index and no columns, and its preview is empty: with no
  input layout, the vertex shader receives no attributes, only `SV_VertexID`, and reads everything
  else from the mesh's buffer itself.
- **Texture Viewer** shows the render target after the selected event. Selecting
  `ClearRenderTargetView` then a `DrawIndexedInstanced` shows the `hdr target` before and after
  that drawable: its values are the exposed scene, before tone mapping, so they can be above 1.
  Selecting the tone map pass's `DrawInstanced` shows the back buffer, whose status line reads
  `R8G8B8A8_UNORM Viewed as sRGB`: RenderDoc decodes the stored bytes as sRGB, so the values it
  shows are linear, like the shader's output. Right-click a pixel to pick it, and **Debug** in the
  Pixel Context panel steps through that draw's `pixelMain` for that pixel, in HLSL.
