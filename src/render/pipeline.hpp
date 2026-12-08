#ifndef REAL_RENDER_PIPELINE_HPP
#define REAL_RENDER_PIPELINE_HPP

#include "real/render/error.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>

#include "d3d12.hpp"

// The root signatures and pipeline states the renderer draws and computes with. See
// docs/adr/0013-drawing-the-first-triangle.md,
// docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md,
// docs/adr/0026-physically-based-shading-in-physical-light-units.md,
// docs/adr/0029-image-based-lighting-from-an-hdr-environment.md and
// docs/adr/0030-cut-out-and-transparent-materials.md.

namespace real::render::detail {

// The root parameter holding the draw constants: 32-bit values the shaders read as
// ConstantBuffer<DrawConstants> at register b0, set for each draw.
inline constexpr UINT kDrawConstantsParameter = 0;
// The root parameter holding the frame constants: a constant buffer the shaders read as
// ConstantBuffer<FrameConstants> at register b1, set once per frame. Unlike the draw constants they
// live in memory rather than in the root signature, which has room for 64 32-bit values in all and
// would not fit the shadow map's matrix as well (docs/adr/0028-directional-light-shadows.md).
inline constexpr UINT kFrameConstantsParameter = 1;

// How many 32-bit values the draw constants hold: the drawable's clipFromLocal matrix (16), the top
// three rows of its transform (12), its material's base colour (4), the indices in the descriptor
// heap of its mesh's vertex buffer and of its base colour texture, its metallic and roughness, the
// indices of its metallic-roughness, emissive and occlusion textures, its occlusion strength, its
// emissive luminance (3), its normal scale, the index of its normal texture, its alpha cutoff, and
// its object ID for picking.
inline constexpr UINT kDrawConstantCount = 47;
// How many 32-bit values the tone map pass sets in the draw constants' root parameter: the frame's
// clear colour, the index in the descriptor heap of the high dynamic range target, and the tone
// mapper.
inline constexpr UINT kToneMapConstantCount = 6;
static_assert(kToneMapConstantCount <= kDrawConstantCount);
// How many 32-bit values the background pass sets there: the matrix from clip space to the
// direction the environment is sampled in (16), the camera's exposure multiplier, and the index in
// the descriptor heap of the environment's source cubemap.
inline constexpr UINT kBackgroundConstantCount = 18;
static_assert(kBackgroundConstantCount <= kDrawConstantCount);
// How many 32-bit values the outline pass sets there: the outline's colour (3), the index in the
// descriptor heap of the selection mask, and the outline's width.
inline constexpr UINT kOutlineConstantCount = 5;
static_assert(kOutlineConstantCount <= kDrawConstantCount);
// Direct3D 12 allows a root signature 64 32-bit values in all; a root constant buffer view takes
// two. Another material input needs the material's values moved out of the root signature, into a
// buffer the draw constants point to.
static_assert(kDrawConstantCount + 2 <= 64);

// The compute root signature's one root parameter: 32-bit values the compute shaders read as a
// ConstantBuffer at register b0, set for each dispatch.
inline constexpr UINT kComputeConstantsParameter = 0;
// How many 32-bit values the compute root constants hold: as many as the compute shader that needs
// the most. The environment's need the indices of the views they read and write and a roughness.
inline constexpr UINT kComputeConstantCount = 3;

// The one root signature every graphics pipeline uses. It lets shaders index the CBV/SRV/UAV
// descriptor heap directly (ResourceDescriptorHeap[]), passes them the draw and frame constants,
// and gives the pixel shader three static samplers: at register s0, linear filtering between texels
// and mip levels, 8x anisotropic, repeating outside 0 to 1
// (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md); at register s1, the shadow map's
// comparison sampler, which compares the four texels around a point with GREATER_EQUAL, for
// reversed-Z, blends the four results bilinearly, and counts a point outside the map as lit
// (docs/adr/0028-directional-light-shadows.md); at register s2, bilinear filtering of the most
// detailed mip level, clamped to the edge texels, for lookup tables
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md). Fails with
// PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12RootSignature>, Error>
createRootSignature(ID3D12Device& device);

// The one root signature every compute pipeline uses: like the graphics one, it lets shaders index
// the descriptor heap directly, and it passes them kComputeConstantCount root constants. Its one
// static sampler, at register s0, filters linearly between texels and mip levels, repeats across a
// texture's left and right edges and is clamped at its top and bottom ones, as an equirectangular
// panorama needs (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md). Fails with
// PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12RootSignature>, Error>
createComputeRootSignature(ID3D12Device& device);

// Which triangles a drawable's pipeline leaves out, front faces being counterclockwise (see "front
// face" in CONTEXT.md). A double-sided material is drawn without culling, every other with its back
// faces culled (docs/adr/0030-cut-out-and-transparent-materials.md).
enum class Culling : std::uint8_t {
    BackFaces,
    None,
};

// How many values Culling has, for tables of pipelines indexed by it.
inline constexpr std::size_t kCullingCount = 2;

// Whether a drawable's pipeline leaves pixels out by their coverage (see "coverage" and "cut-out"
// in CONTEXT.md). A cut-out material's discards those whose coverage is below its cutoff; every
// other material's ignores coverage and has no discard, so that the GPU can test depth before it
// shades (docs/adr/0030-cut-out-and-transparent-materials.md).
enum class Coverage : std::uint8_t {
    Ignored,
    CutOut,
};

// How many values Coverage has, for tables of pipelines indexed by it.
inline constexpr std::size_t kCoverageCount = 2;

// The pipeline that draws FrameDesc's drawables into a render target and a depth buffer of the
// given formats: no input layout, counterclockwise front faces, the given culling, a reversed-Z
// depth test that keeps the nearer, greater depth (docs/math-conventions.md), and the pixel shader
// for the given coverage. Fails with PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createMeshPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                   DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat, Coverage coverage,
                   Culling culling);

// Which faces a transparent drawable's pipeline draws, culling the others. A single-sided
// transparent drawable is drawn once, front faces only; a double-sided one twice, back faces first,
// so that a convex mesh's far side never covers its near side
// (docs/adr/0030-cut-out-and-transparent-materials.md).
enum class Face : std::uint8_t {
    Front,
    Back,
};

// How many values Face has, for tables of pipelines indexed by it.
inline constexpr std::size_t kFaceCount = 2;

// The pipeline that blends transparent drawables over what the target already holds, by their
// coverage: the colour as lit × α + target × (1 − α), and alpha, how much of the pixel is covered,
// as α + target × (1 − α). Like the mesh pipeline, but drawing only the given faces, with the
// transparent pixel shader, and testing depth without writing it, so that a transparent surface
// hides neither what lies behind it nor another transparent surface drawn later. Fails with
// PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createTransparentPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                          DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat, Face drawn);

// The pipeline that draws FrameDesc's drawables into the shadow map, a depth buffer of the given
// format, from the light: no render target, the given culling, and otherwise the mesh pipeline's
// reversed-Z depth test. Ignoring coverage, it is depth only, with no pixel shader; cutting out,
// its pixel shader discards where coverage is below the cutoff. Its rasterizer pushes each depth
// away from the light by Shadows' constantDepthBias and slopeScaledDepthBias, neither negative.
// Fails with PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createShadowPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                     DXGI_FORMAT depthFormat, Coverage coverage, Culling culling,
                     int constantDepthBias, float slopeScaledDepthBias);

// The pipeline that draws FrameDesc's drawables' object IDs into the ID target, a render target of
// the given integer format, with a depth buffer of the given format, when picking
// (docs/adr/0031-editing-scenes.md): the shadow pass's vertex shader, the given culling, the mesh
// pipeline's reversed-Z depth test, and the pick pixel shader for the given coverage. Transparent
// drawables are drawn with it too, as if they were opaque. Fails with PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createPickPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature, DXGI_FORMAT idFormat,
                   DXGI_FORMAT depthFormat, Coverage coverage, Culling culling);

// The pipeline that marks selected drawables' pixels in the selection mask, a render target of the
// given format, for the selection outline (docs/adr/0031-editing-scenes.md): the shadow pass's
// vertex shader, the given culling, no depth buffer, so that drawables in front hide nothing, and
// the selection mask pixel shader for the given coverage. Transparent drawables are drawn with it
// too, as if they were opaque. Fails with PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createSelectionMaskPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                            DXGI_FORMAT maskFormat, Coverage coverage, Culling culling);

// The pipeline that draws the environment behind the scene into a render target and a depth buffer
// of the given formats with one full-screen triangle at depth 0: no input layout, no culling, and a
// depth test that passes only where the depth buffer still holds the 0 it was cleared to, without
// writing depth (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md). Fails with
// PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createBackgroundPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                         DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat);

// The pipeline that tone maps the high dynamic range target into a render target of the given
// format with one full-screen triangle: no input layout, no vertex buffer, no culling and no depth
// buffer. Fails with PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createToneMapPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                      DXGI_FORMAT renderTargetFormat);

// The pipeline that draws the selection outline from the selection mask into a render target of the
// given format, as the tone map pipeline draws, with the outline pixel shader, which leaves every
// pixel outside the outline as it is. Fails with PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createOutlinePipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                      DXGI_FORMAT renderTargetFormat);

// The side of every compute shader's square thread groups. Must match their numthreads.
inline constexpr UINT kComputeGroupSize = 8;

// The renderer's compute shaders (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md).
enum class ComputeShader : std::uint8_t {
    // Fills the BRDF lookup table (src/render/shaders/brdf_lookup_table.hlsl).
    BrdfLookupTable,
    // The passes that make an environment's cubemaps (src/render/shaders/environment.hlsl).
    PanoramaToCube,
    DownsampleCube,
    CopyCube,
    PrefilterSpecular,
    ConvolveIrradiance,
};

// The pipeline that runs the compute shader, one thread per texel it writes. Fails with
// PipelineCreationFailed.
[[nodiscard]] std::expected<ComPtr<ID3D12PipelineState>, Error>
createComputePipeline(ID3D12Device& device, ID3D12RootSignature& computeRootSignature,
                      ComputeShader shader);

} // namespace real::render::detail

#endif // REAL_RENDER_PIPELINE_HPP
