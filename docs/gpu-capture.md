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
| 4    | `Barrier`                                  | Moves the back buffer from `LAYOUT_COMMON` (as presenting left it) to `LAYOUT_RENDER_TARGET`. |
| 5    | **`ClearRenderTargetView`**                | Fills the back buffer with the clear colour, (0.01, 0.02, 0.08, 1) in linear colour.          |
| 6–13 | `SetDescriptorHeaps`                       | Makes the `shader descriptors` heap the one `ResourceDescriptorHeap[]` reads in shaders.      |
|      | `SetGraphicsRootSignature`                 | Binds the `bindless root signature`.                                                          |
|      | `SetPipelineState`                         | Binds the `triangle pipeline`.                                                                |
|      | `SetGraphicsRoot32BitConstant`             | Writes the index of this frame slot's vertex buffer descriptor into the root constants.       |
|      | `RSSetViewports`, `RSSetScissorRects`      | Map clip space to the whole back buffer, here 1280×720 pixels.                                |
|      | `OMSetRenderTargets`                       | Draws into the current back buffer.                                                           |
|      | `IASetPrimitiveTopology`                   | Every three vertices form one triangle (`TRIANGLELIST`).                                      |
| 14   | **`DrawInstanced(3, 1)`**                  | **The draw call**: three vertices, one instance.                                              |
| 15   | `Barrier`                                  | Moves the back buffer back to `LAYOUT_COMMON` so it can be presented.                         |
| 16   | **`Close`**                                | Ends recording; the list is submitted to the `direct queue` with `ExecuteCommandLists`.       |
| 17   | **`Present`**                              | Hands the back buffer to the operating system to show.                                        |

The exact EIDs depend on the capture; the order does not.

The **Timeline** at the top marks, for the resource selected (the back buffer, by default), each
event that uses it: the barriers, the clear and the draw that writes to it.

The barriers are Enhanced Barriers ([ADR-0007](adr/0007-direct3d-12-on-windows.md)): select one
and the **API Inspector** shows its sync, access and layout before and after.

Everything that was created before the frame (the queue, the root signature, the pipeline, the
buffers) is not in this list; RenderDoc records it separately so it can recreate it on replay.

## Pipeline State: how the draw is set up

Select `DrawInstanced` in the Event Browser and open **Pipeline State**. It shows the state the
draw ran with, stage by stage:

- **IA (input assembler)**: no input layout and no vertex buffers. That is intended: vertices are
  *pulled* by the vertex shader rather than fed to it (ADR-0013). Only the topology is set.
- **VS (vertex shader)**: `vertexMain` from `src/render/shaders/triangle.hlsl`. The root signature
  has one parameter, a block of 32-bit root constants, whose first value is the descriptor index
  the shader reads its vertex buffer through. The root signature has the flag
  `CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED` and no descriptor tables, which is what makes
  `ResourceDescriptorHeap[index]` legal. Because no buffer is bound through a table, RenderDoc
  lists none under the stage's resources; the buffer is found through the heap instead.
- **RS (rasterizer)**: `FillMode SOLID`, `CullMode BACK`, `FrontCounterClockwise TRUE`. This is
  the engine's front-face convention (see *Front face* in `CONTEXT.md`): a triangle whose corners
  appear clockwise on screen is culled.
- **PS (pixel shader)**: `pixelMain`, which returns the interpolated colour unchanged.
- **OM (output merger)**: one render target, blending off, no depth buffer. The back buffer itself
  is `R8G8B8A8_UNORM`, because a flip-model swap chain cannot be created with an sRGB format, but
  its render target view is `R8G8B8A8_UNORM_SRGB`. The view is what encodes the shader's linear
  colour as sRGB when it is written.

Stages the draw does not use (HS, DS, GS, CS) are greyed out. **Show Unused Items** and **Show
Empty Items** list what is hidden.

## Resources

The **Resource Inspector** lists the objects the frame uses, under the names the renderer gives
them with `SetName`: `direct queue`, `frame fence`, `frame command list`, the frame slot's command
allocator, the back buffer the frame drew into (for example `back buffer 2`), `back buffer views`,
`shader descriptors`, `bindless root signature`, `triangle pipeline`, and `frame 0 vertices` and
`frame 1 vertices`, one upload buffer per frame slot. Objects the frame does not touch, such as
the other back buffers, are left out of the capture.

Some objects belong to RenderDoc itself, such as `FontTex`, `m_MeshletBuf` and
`m_ReadbackBuffer`. They are part of its overlay and replay and not the engine's.

To see the vertices, open `frame 0 vertices` (or `frame 1`, depending on the slot the captured
frame used) as a buffer and give it the format `float3 position; float4 color;`. Each vertex is 28
bytes, packed tightly, matching `real::render::Vertex` and the HLSL `Vertex`; the first three are
the triangle's red, green and blue corners. The buffer holds room for more vertices than are drawn;
only the first three are read.

## Mesh Viewer and Texture Viewer: checking the result

- **Mesh Viewer**, with the draw selected, shows **VS Output**: the three clip-space positions
  `SV_Position` (−0.5, −0.5), (0.5, −0.5) and (0, 0.5), and their colours, as the vertex shader
  produced them. The **VS Out** preview tab draws them. **VS Input** has only the vertex number and
  index and no columns, and its preview is empty: with no input layout, the vertex shader receives
  no attributes, only `SV_VertexID`, and reads everything else from the buffer itself.
- **Texture Viewer** shows the back buffer after the selected event. Selecting
  `ClearRenderTargetView` then `DrawInstanced` shows the frame before and after the triangle. Its
  status line reads `R8G8B8A8_UNORM Viewed as sRGB`: RenderDoc decodes the stored bytes as sRGB, so
  the values it shows are linear, like the shader's output. Right-click a pixel to pick it, and
  **Debug** in the Pixel Context panel steps through `pixelMain` for that pixel, in HLSL.
