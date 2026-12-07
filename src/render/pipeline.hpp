#ifndef REAL_RENDER_PIPELINE_HPP
#define REAL_RENDER_PIPELINE_HPP

#include "real/render/error.hpp"

#include <expected>

#include "d3d12.hpp"

// The root signature and pipeline states the renderer draws with. See
// docs/adr/0013-drawing-the-first-triangle.md,
// docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md and
// docs/adr/0026-physically-based-shading-in-physical-light-units.md.

namespace real::render::detail {

// The root parameter holding the draw constants: 32-bit values the shaders read as
// ConstantBuffer<DrawConstants> at register b0, set for each draw.
inline constexpr UINT kDrawConstantsParameter = 0;
// The root parameter holding the frame constants: 32-bit values the pixel shader reads as
// ConstantBuffer<FrameConstants> at register b1, set once per frame.
inline constexpr UINT kFrameConstantsParameter = 1;

// How many 32-bit values the draw constants hold: the drawable's clipFromLocal matrix (16), the top
// three rows of its transform (12), its material's base colour (4), the indices in the descriptor
// heap of its mesh's vertex buffer and of its base colour texture, its metallic and roughness, the
// indices of its metallic-roughness, emissive and occlusion textures, its occlusion strength, its
// emissive luminance (3), its normal scale, and the index of its normal texture.
inline constexpr UINT kDrawConstantCount = 45;
// How many 32-bit values the frame constants hold: the way towards the light (3) and the exposure,
// the light's illuminance and the ambient light's sky and ground luminances, each padded to four,
// then the camera's position (3).
inline constexpr UINT kFrameConstantCount = 19;
// How many 32-bit values the tone map pass sets in the draw constants' root parameter: the frame's
// clear colour, the index in the descriptor heap of the high dynamic range target, and the tone
// mapper.
inline constexpr UINT kToneMapConstantCount = 6;
static_assert(kToneMapConstantCount <= kDrawConstantCount);
// Direct3D 12 allows a root signature 64 32-bit values in all, which these use up. Another material
// input needs the material's values moved out of the root signature, into a buffer the draw
// constants point to.
static_assert(kDrawConstantCount + kFrameConstantCount <= 64);

// The one root signature every pipeline uses. It lets shaders index the CBV/SRV/UAV descriptor
// heap directly (ResourceDescriptorHeap[]), passes them the draw and frame constants, and gives the
// pixel shader one static sampler at register s0: linear filtering between texels and mip levels,
// 8x anisotropic, repeating outside 0 to 1 (docs/adr/0022-meshes-materials-and-textures-on-the-
// gpu.md). Fails with PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12RootSignature>, Error>
createRootSignature(ID3D12Device& device);

// The pipeline that draws FrameDesc's drawables into a render target and a depth buffer of the
// given formats: no input layout, counterclockwise front faces, back faces culled, and a
// reversed-Z depth test that keeps the nearer, greater depth (docs/math-conventions.md). Fails
// with PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createMeshPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                   DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat);

// The pipeline that tone maps the high dynamic range target into a render target of the given
// format with one full-screen triangle: no input layout, no vertex buffer, no culling and no depth
// buffer. Fails with PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createToneMapPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                      DXGI_FORMAT renderTargetFormat);

} // namespace real::render::detail

#endif // REAL_RENDER_PIPELINE_HPP
