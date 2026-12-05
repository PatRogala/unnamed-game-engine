# ADR-0007: Direct3D 12 on Windows, used directly

- Status: Accepted
- Date: 2026-12-05

## Context

The engine needs a graphics API before any rendering code exists. The project targets Windows
x64, and the developer is learning engine development, so what the API teaches matters as much
as what it can do. [ADR-0006](0006-math-conventions.md) ruled out OpenGL and left the clip-space
Y direction and reversed-Z to this decision. The development machine has an NVIDIA RTX 3070,
which supports every feature listed below.

The options considered:

1. **Direct3D 12, used directly.** Windows and Xbox only. The best-integrated Windows tooling
   (PIX, the debug layer, DRED) and the API most Windows engines use. It has the same explicit
   model as Vulkan (command lists, pipeline state objects, descriptors, barriers) with somewhat
   less ceremony.
2. **Vulkan 1.3, used directly.** Cross-platform (native Linux, macOS through MoltenVK) with
   excellent validation layers. More verbose, and its cross-platform reach is worth nothing while
   the engine targets Windows only.
3. **bgfx.** A mature, BSD-2-licensed rendering library over D3D11/12, Vulkan, Metal, and GL, in
   vcpkg. It gets pixels on screen fastest, but it hides command buffers, synchronization, and
   GPU memory, which are most of what there is to learn here. It also brings its own shader
   dialect and compiler, has no mesh shaders or ray tracing, and has a long list of transitive
   dependencies.
4. **SDL3's GPU API.** A thinner layer than bgfx that keeps command buffers and render passes,
   but with the same feature ceiling and a simplified binding model.
5. **An own render hardware interface (RHI) over two native APIs.** What large engines do, but it
   would be designed before either API is understood, for a second platform nobody needs yet.

## Decision

- **Direct3D 12, called directly** from the `render` subsystem. There is no API-neutral
  abstraction layer. If a second API is ever needed, that need justifies an RHI, designed with
  experience of the first.
- **Windows x64 is the only platform.** Steam Deck could only ever run the Windows build through
  Proton; native Linux and macOS are out of scope.
- **Baseline**:
  - The **D3D12 Agility SDK** (vcpkg `directx12-agility`) ships a current D3D12 runtime with the
    application, together with **`directx-headers`** (latest headers and `d3dx12.h`).
  - Minimum **feature level 12_2** (DirectX 12 Ultimate: RTX 20 series, RX 6000 series, or
    newer). There is no older hardware to support.
  - **Bindless resources**: shaders index descriptor heaps directly (Shader Model 6.6
    `ResourceDescriptorHeap[]`) instead of through per-draw descriptor tables.
  - **Enhanced Barriers** for synchronization, not the legacy resource-state barriers.
- **Shaders are HLSL**, compiled to DXIL by **DXC** (vcpkg `directx-dxc`) at build time by a
  CMake step, so a broken shader fails the build. Runtime compilation is added only for hot
  reload, when that is wanted.
- **COM objects are owned by `Microsoft::WRL::ComPtr`**, which never appears in headers outside
  the `render` subsystem.
- **Debugging**: the D3D12 debug layer and DRED are enabled in builds with assertions enabled,
  and debug-layer messages go to the engine log under a `render` category. GPU-based validation
  is opt-in at runtime because it is slow. PIX is the documented GPU debugger; WinPixEventRuntime
  (vcpkg `winpixevent`) is added when a frame has passes worth labelling.
- **Clip-space Y**: Direct3D's clip-space +y points up the screen, as GLM's projections already
  assume, and the viewport transform maps it to the top-left framebuffer origin. No Y flip is
  needed anywhere.
- **Reversed-Z** is adopted: the near plane maps to depth 1 and the far plane to 0, with a
  `GREATER` depth test and a clear value of 0. It is implemented with the first depth buffer,
  which also updates ADR-0006's tests.
- **Not part of this decision**, deliberately: the number of frames in flight and the fence
  scheme, swap-chain settings (flip model, buffer count, vsync, tearing), HDR output and the
  back-buffer format, the main loop's structure, and GPU memory suballocation. Each is decided by
  the change that introduces it. D3D12 Memory Allocator (vcpkg `d3d12-memory-allocator`) is the
  intended choice once committed resources become a measured problem.

## Consequences

- The `render` subsystem includes Windows and D3D12 headers; nothing outside it does.
- Development requires a DirectX 12 Ultimate GPU and a recent Windows 10 or 11 that supports the
  Agility SDK.
- DirectXMath and DirectXTK12 are not used: GLM is the math library, and DirectXTK12 would
  overlap with the renderer this project exists to write.
- Dependencies named here are added to `vcpkg.json` by the change that first uses them, not
  ahead of time.
- Learning material: Microsoft's DirectX-Graphics-Samples and the D3D12 specs on GitHub are the
  primary references. There are fewer community tutorials than for Vulkan, and most of them use
  legacy barriers and descriptor tables rather than the baseline above.
