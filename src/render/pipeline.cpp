#include "pipeline.hpp"

#include "real/assert.hpp"
#include "real/log.hpp"

#include <directx/d3dx12_core.h>

#include <array>
#include <limits>
#include <span>
#include <string>
#include <string_view>

#include "shaders/kBackgroundPixelShader.h"
#include "shaders/kBackgroundVertexShader.h"
#include "shaders/kBrdfLookupTableShader.h"
#include "shaders/kConvolveIrradianceShader.h"
#include "shaders/kCopyCubeShader.h"
#include "shaders/kDownsampleCubeShader.h"
#include "shaders/kMeshCutoutPixelShader.h"
#include "shaders/kMeshPixelShader.h"
#include "shaders/kMeshTransparentPixelShader.h"
#include "shaders/kMeshVertexShader.h"
#include "shaders/kOutlinePixelShader.h"
#include "shaders/kPanoramaToCubeShader.h"
#include "shaders/kPickCutoutPixelShader.h"
#include "shaders/kPickPixelShader.h"
#include "shaders/kPrefilterSpecularShader.h"
#include "shaders/kSelectionMaskCutoutPixelShader.h"
#include "shaders/kSelectionMaskPixelShader.h"
#include "shaders/kShadowCutoutPixelShader.h"
#include "shaders/kShadowVertexShader.h"
#include "shaders/kToneMapPixelShader.h"
#include "shaders/kToneMapVertexShader.h"

namespace real::render::detail {

namespace {

D3D12_SHADER_BYTECODE bytecode(std::span<const unsigned char> shader) {
    return {.pShaderBytecode = shader.data(), .BytecodeLength = shader.size_bytes()};
}

constexpr D3D12_SHADER_BYTECODE kNoShader{.pShaderBytecode = nullptr, .BytecodeLength = 0};

// What the mesh and shadow pipelines share, and the background pipeline starts from: the root
// signature, no input layout, counterclockwise front faces with back faces culled, and a
// reversed-Z depth test into a depth buffer of the given format. Neither shader nor render target
// is set.
D3D12_GRAPHICS_PIPELINE_STATE_DESC meshPipelineDesc(ID3D12RootSignature& rootSignature,
                                                    DXGI_FORMAT depthFormat) {
    // Direct3D's default treats clockwise corners as the front face; the engine's convention is
    // counterclockwise, like glTF (docs/math-conventions.md).
    CD3DX12_RASTERIZER_DESC rasterizer{D3D12_DEFAULT};
    rasterizer.CullMode = D3D12_CULL_MODE_BACK;
    rasterizer.FrontCounterClockwise = TRUE;

    // The default tests depth and writes it, without stencil. Reversed-Z puts nearer points at
    // greater depths, so a pixel is drawn only if it is nearer than what is already there.
    CD3DX12_DEPTH_STENCIL_DESC depthStencil{D3D12_DEFAULT};
    depthStencil.DepthFunc = D3D12_COMPARISON_FUNC_GREATER;

    return {
        .pRootSignature = &rootSignature,
        .VS = kNoShader,
        .PS = kNoShader,
        .DS = kNoShader,
        .HS = kNoShader,
        .GS = kNoShader,
        .StreamOutput = {.pSODeclaration = nullptr,
                         .NumEntries = 0,
                         .pBufferStrides = nullptr,
                         .NumStrides = 0,
                         .RasterizedStream = 0},
        // Opaque: each pixel shader result replaces what is in the render target.
        .BlendState = CD3DX12_BLEND_DESC{D3D12_DEFAULT},
        .SampleMask = std::numeric_limits<UINT>::max(),
        .RasterizerState = rasterizer,
        .DepthStencilState = depthStencil,
        // No input layout: the vertex shader reads its vertices from a buffer itself.
        .InputLayout = {.pInputElementDescs = nullptr, .NumElements = 0},
        .IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED,
        .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
        .NumRenderTargets = 0,
        .RTVFormats = {},
        .DSVFormat = depthFormat,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .NodeMask = 0,
        .CachedPSO = {.pCachedBlob = nullptr, .CachedBlobSizeInBytes = 0},
        .Flags = D3D12_PIPELINE_STATE_FLAG_NONE,
    };
}

D3D12_CULL_MODE cullMode(Culling culling) {
    switch (culling) {
    case Culling::BackFaces:
        return D3D12_CULL_MODE_BACK;
    case Culling::None:
        return D3D12_CULL_MODE_NONE;
    }
    REAL_UNREACHABLE();
}

// A drawable pipeline's name, as debugging tools show it: what it draws, after its coverage and
// culling where they are not the usual ones, such as "cut-out double-sided mesh pipeline".
std::wstring drawablePipelineName(Coverage coverage, Culling culling, std::wstring_view pipeline) {
    std::wstring name;
    if (coverage == Coverage::CutOut) {
        name += L"cut-out ";
    }
    if (culling == Culling::None) {
        name += L"double-sided ";
    }
    name += pipeline;
    return name;
}

// A pipeline that draws one triangle covering a whole render target of the given format, its
// corners made from SV_VertexID by the tone map pass's vertex shader, with the given pixel shader:
// no input layout, no culling, no depth buffer, and each pixel shader result replacing what is
// there.
D3D12_GRAPHICS_PIPELINE_STATE_DESC fullScreenPipelineDesc(ID3D12RootSignature& rootSignature,
                                                          D3D12_SHADER_BYTECODE pixelShader,
                                                          DXGI_FORMAT renderTargetFormat) {
    // The one triangle covers the target whichever way it winds.
    CD3DX12_RASTERIZER_DESC rasterizer{D3D12_DEFAULT};
    rasterizer.CullMode = D3D12_CULL_MODE_NONE;

    CD3DX12_DEPTH_STENCIL_DESC depthStencil{D3D12_DEFAULT};
    depthStencil.DepthEnable = FALSE;
    depthStencil.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;

    return {
        .pRootSignature = &rootSignature,
        .VS = bytecode(kToneMapVertexShader),
        .PS = pixelShader,
        .DS = kNoShader,
        .HS = kNoShader,
        .GS = kNoShader,
        .StreamOutput = {.pSODeclaration = nullptr,
                         .NumEntries = 0,
                         .pBufferStrides = nullptr,
                         .NumStrides = 0,
                         .RasterizedStream = 0},
        // Opaque: each pixel shader result replaces what the target holds.
        .BlendState = CD3DX12_BLEND_DESC{D3D12_DEFAULT},
        .SampleMask = std::numeric_limits<UINT>::max(),
        .RasterizerState = rasterizer,
        .DepthStencilState = depthStencil,
        // No input layout: the vertex shader makes its corners from SV_VertexID.
        .InputLayout = {.pInputElementDescs = nullptr, .NumElements = 0},
        .IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED,
        .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
        .NumRenderTargets = 1,
        .RTVFormats = {renderTargetFormat},
        .DSVFormat = DXGI_FORMAT_UNKNOWN,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .NodeMask = 0,
        .CachedPSO = {.pCachedBlob = nullptr, .CachedBlobSizeInBytes = 0},
        .Flags = D3D12_PIPELINE_STATE_FLAG_NONE,
    };
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createPipeline(ID3D12Device& device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
               const wchar_t* name) {
    ComPtr<ID3D12PipelineState> pipeline;
    if (const HRESULT result = device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateGraphicsPipelineState failed: {}", describe(result));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    pipeline->SetName(name);
    return pipeline;
}

// Serializes the description and creates the root signature it describes.
std::expected<ComPtr<ID3D12RootSignature>, Error>
createRootSignatureFrom(ID3D12Device& device, const D3D12_VERSIONED_ROOT_SIGNATURE_DESC& desc,
                        const wchar_t* name) {
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> errors;
    if (const HRESULT result = D3D12SerializeVersionedRootSignature(&desc, &serialized, &errors);
        FAILED(result)) {
        // The descriptions in this file are all there is to serialize, so this is a bug in one.
        const std::string_view message =
            errors != nullptr
                ? std::string_view{static_cast<const char*>(errors->GetBufferPointer()),
                                   errors->GetBufferSize()}
                : std::string_view{};
        REAL_LOG_CRITICAL(Render, "could not serialize a root signature: {} {}", describe(result),
                          message);
        REAL_UNREACHABLE();
    }

    ComPtr<ID3D12RootSignature> rootSignature;
    if (const HRESULT result =
            device.CreateRootSignature(0, serialized->GetBufferPointer(),
                                       serialized->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateRootSignature failed: {}", describe(result));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    rootSignature->SetName(name);
    return rootSignature;
}

} // namespace

std::expected<ComPtr<ID3D12RootSignature>, Error> createRootSignature(ID3D12Device& device) {
    const std::array<D3D12_ROOT_PARAMETER1, 2> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.ShaderRegister = 0,
                          .RegisterSpace = 0,
                          .Num32BitValues = kDrawConstantCount},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL,
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV,
            // The renderer writes a frame's constants before it records the frame and leaves them
            // alone until the GPU has finished it, which lets the driver read them early.
            .Descriptor = {.ShaderRegister = 1,
                           .RegisterSpace = 0,
                           .Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
    }};
    // Every material's textures are sampled the same way, so one sampler fixed in the root
    // signature is enough for them all and needs no sampler heap. Anisotropic filtering is linear
    // between mip levels too.
    constexpr UINT kMaxAnisotropy = 8;
    const std::array<D3D12_STATIC_SAMPLER_DESC, 3> samplers{{
        {
            .Filter = D3D12_FILTER_ANISOTROPIC,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .MipLODBias = 0.0F,
            .MaxAnisotropy = kMaxAnisotropy,
            // Used only by comparison filters.
            .ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER,
            // Used only by the border address mode.
            .BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK,
            .MinLOD = 0.0F,
            .MaxLOD = D3D12_FLOAT32_MAX,
            .ShaderRegister = 0,
            .RegisterSpace = 0,
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
        // The shadow map's: each of the four texels around the point is compared with the point's
        // depth in the light's view, and the four results are blended bilinearly, which softens a
        // shadow's edge across one texel. Reversed-Z puts what is nearer the light at greater
        // depths, so a point is lit where its depth is at least the texel's. Outside the map the
        // border's depth of 0, infinitely far from the light, leaves every point lit.
        {
            .Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .MipLODBias = 0.0F,
            .MaxAnisotropy = 1,
            .ComparisonFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL,
            .BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK,
            .MinLOD = 0.0F,
            .MaxLOD = 0.0F,
            .ShaderRegister = 1,
            .RegisterSpace = 0,
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
        // Lookup tables' and the environment's: bilinear between the texels' centres, and the edge
        // texels' values beyond them, so that a table's first and last texels hold the values at
        // their own centres; linear between mip levels, for the environment's specular cubemap,
        // whose levels stand for roughnesses. A cubemap is filtered across its faces' edges
        // whatever the address mode.
        {
            .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .MipLODBias = 0.0F,
            .MaxAnisotropy = 1,
            .ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER,
            .BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK,
            .MinLOD = 0.0F,
            .MaxLOD = D3D12_FLOAT32_MAX,
            .ShaderRegister = 2,
            .RegisterSpace = 0,
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
    }};
    // Bindless (docs/adr/0007-direct3d-12-on-windows.md): shaders find their resources in the
    // descriptor heap by index, so the root signature declares no descriptor tables.
    const D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{
        .Version = D3D_ROOT_SIGNATURE_VERSION_1_1,
        .Desc_1_1 = {.NumParameters = static_cast<UINT>(parameters.size()),
                     .pParameters = parameters.data(),
                     .NumStaticSamplers = static_cast<UINT>(samplers.size()),
                     .pStaticSamplers = samplers.data(),
                     .Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED},
    };
    static_assert(kDrawConstantsParameter == 0, "the draw constants are the first parameter");
    static_assert(kFrameConstantsParameter == 1, "the frame constants are the second parameter");
    return createRootSignatureFrom(device, desc, L"bindless root signature");
}

std::expected<ComPtr<ID3D12RootSignature>, Error> createComputeRootSignature(ID3D12Device& device) {
    const D3D12_ROOT_PARAMETER1 parameter{
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
        .Constants = {.ShaderRegister = 0,
                      .RegisterSpace = 0,
                      .Num32BitValues = kComputeConstantCount},
        // A compute pipeline has only the one stage.
        .ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL,
    };
    const D3D12_STATIC_SAMPLER_DESC sampler{
        .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
        .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
        .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .MipLODBias = 0.0F,
        .MaxAnisotropy = 1,
        // Used only by comparison filters.
        .ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER,
        // Used only by the border address mode.
        .BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK,
        .MinLOD = 0.0F,
        .MaxLOD = D3D12_FLOAT32_MAX,
        .ShaderRegister = 0,
        .RegisterSpace = 0,
        .ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL,
    };
    const D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{
        .Version = D3D_ROOT_SIGNATURE_VERSION_1_1,
        .Desc_1_1 = {.NumParameters = 1,
                     .pParameters = &parameter,
                     .NumStaticSamplers = 1,
                     .pStaticSamplers = &sampler,
                     .Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED},
    };
    static_assert(kComputeConstantsParameter == 0, "the compute constants are the only parameter");
    return createRootSignatureFrom(device, desc, L"compute root signature");
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createMeshPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                   DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat, Coverage coverage,
                   Culling culling) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = meshPipelineDesc(rootSignature, depthFormat);
    desc.VS = bytecode(kMeshVertexShader);
    desc.PS = coverage == Coverage::CutOut ? bytecode(kMeshCutoutPixelShader)
                                           : bytecode(kMeshPixelShader);
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = renderTargetFormat;
    desc.RasterizerState.CullMode = cullMode(culling);
    return createPipeline(device, desc,
                          drawablePipelineName(coverage, culling, L"mesh pipeline").c_str());
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createTransparentPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                          DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat, Face drawn) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = meshPipelineDesc(rootSignature, depthFormat);
    desc.VS = bytecode(kMeshVertexShader);
    desc.PS = bytecode(kMeshTransparentPixelShader);
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = renderTargetFormat;
    desc.RasterizerState.CullMode =
        drawn == Face::Front ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_FRONT;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    // The pixel shader writes the lit colour and the coverage as alpha, not multiplied by it.
    D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
    blend.BlendEnable = TRUE;
    blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOp = D3D12_BLEND_OP_ADD;
    blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    return createPipeline(device, desc,
                          drawn == Face::Front ? L"transparent mesh pipeline"
                                               : L"transparent back-face mesh pipeline");
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createShadowPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                     DXGI_FORMAT depthFormat, Coverage coverage, Culling culling,
                     int constantDepthBias, float slopeScaledDepthBias) {
    REAL_ASSERT(constantDepthBias >= 0 && slopeScaledDepthBias >= 0.0F,
                "a depth bias pushes depths away from the light, so it must not be negative");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = meshPipelineDesc(rootSignature, depthFormat);
    desc.VS = bytecode(kShadowVertexShader);
    // Depth only, unless coverage cuts pixels out; with no render target, the pixel shader's only
    // effect is to discard.
    if (coverage == Coverage::CutOut) {
        desc.PS = bytecode(kShadowCutoutPixelShader);
    }
    desc.RasterizerState.CullMode = cullMode(culling);
    // The shadow map is reversed-Z (docs/adr/0028-directional-light-shadows.md): nearer the light
    // is a greater depth, so pushing a depth away from the light makes it smaller, and the biases
    // are negated. The rasterizer adds them to every depth it writes; nothing clamps them.
    desc.RasterizerState.DepthBias = -constantDepthBias;
    desc.RasterizerState.SlopeScaledDepthBias = -slopeScaledDepthBias;
    desc.RasterizerState.DepthBiasClamp = 0.0F;
    return createPipeline(device, desc,
                          drawablePipelineName(coverage, culling, L"shadow pipeline").c_str());
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createPickPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature, DXGI_FORMAT idFormat,
                   DXGI_FORMAT depthFormat, Coverage coverage, Culling culling) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = meshPipelineDesc(rootSignature, depthFormat);
    desc.VS = bytecode(kShadowVertexShader);
    desc.PS = coverage == Coverage::CutOut ? bytecode(kPickCutoutPixelShader)
                                           : bytecode(kPickPixelShader);
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = idFormat;
    desc.RasterizerState.CullMode = cullMode(culling);
    return createPipeline(device, desc,
                          drawablePipelineName(coverage, culling, L"pick pipeline").c_str());
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createSelectionMaskPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                            DXGI_FORMAT maskFormat, Coverage coverage, Culling culling) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = meshPipelineDesc(rootSignature, DXGI_FORMAT_UNKNOWN);
    desc.VS = bytecode(kShadowVertexShader);
    desc.PS = coverage == Coverage::CutOut ? bytecode(kSelectionMaskCutoutPixelShader)
                                           : bytecode(kSelectionMaskPixelShader);
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = maskFormat;
    desc.RasterizerState.CullMode = cullMode(culling);
    desc.DepthStencilState.DepthEnable = FALSE;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    return createPipeline(
        device, desc, drawablePipelineName(coverage, culling, L"selection mask pipeline").c_str());
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createBackgroundPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                         DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = meshPipelineDesc(rootSignature, depthFormat);
    desc.VS = bytecode(kBackgroundVertexShader);
    desc.PS = bytecode(kBackgroundPixelShader);
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = renderTargetFormat;
    // The one triangle covers the target whichever way it winds.
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    // Reversed-Z: a drawable is nearer, at a greater depth, so the triangle's depth of 0 passes
    // only where the buffer still holds the 0 it was cleared to. Nothing is nearer than a drawable
    // there afterwards, so the depth is left as it is.
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    return createPipeline(device, desc, L"background pipeline");
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createToneMapPipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                      DXGI_FORMAT renderTargetFormat) {
    return createPipeline(
        device,
        fullScreenPipelineDesc(rootSignature, bytecode(kToneMapPixelShader), renderTargetFormat),
        L"tone map pipeline");
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createOutlinePipeline(ID3D12Device& device, ID3D12RootSignature& rootSignature,
                      DXGI_FORMAT renderTargetFormat) {
    return createPipeline(
        device,
        fullScreenPipelineDesc(rootSignature, bytecode(kOutlinePixelShader), renderTargetFormat),
        L"outline pipeline");
}

std::expected<ComPtr<ID3D12PipelineState>, Error>
createComputePipeline(ID3D12Device& device, ID3D12RootSignature& computeRootSignature,
                      ComputeShader shader) {
    std::span<const unsigned char> code;
    const wchar_t* name = nullptr;
    switch (shader) {
    case ComputeShader::BrdfLookupTable:
        code = kBrdfLookupTableShader;
        name = L"BRDF lookup table pipeline";
        break;
    case ComputeShader::PanoramaToCube:
        code = kPanoramaToCubeShader;
        name = L"panorama to cube pipeline";
        break;
    case ComputeShader::DownsampleCube:
        code = kDownsampleCubeShader;
        name = L"downsample cube pipeline";
        break;
    case ComputeShader::CopyCube:
        code = kCopyCubeShader;
        name = L"copy cube pipeline";
        break;
    case ComputeShader::PrefilterSpecular:
        code = kPrefilterSpecularShader;
        name = L"prefilter specular pipeline";
        break;
    case ComputeShader::ConvolveIrradiance:
        code = kConvolveIrradianceShader;
        name = L"convolve irradiance pipeline";
        break;
    }
    REAL_ASSERT(name != nullptr, "every compute shader is named above");
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc{
        .pRootSignature = &computeRootSignature,
        .CS = bytecode(code),
        .NodeMask = 0,
        .CachedPSO = {.pCachedBlob = nullptr, .CachedBlobSizeInBytes = 0},
        .Flags = D3D12_PIPELINE_STATE_FLAG_NONE,
    };
    ComPtr<ID3D12PipelineState> pipeline;
    if (const HRESULT result = device.CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateComputePipelineState failed: {}", describe(result));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    pipeline->SetName(name);
    return pipeline;
}

} // namespace real::render::detail
