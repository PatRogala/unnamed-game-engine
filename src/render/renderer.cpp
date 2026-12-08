#include "real/render/renderer.hpp"

#include "real/assert.hpp"
#include "real/log.hpp"
#include "real/platform/window.hpp"
#include "real/render/adapter.hpp"
#include "real/render/camera.hpp"
#include "real/render/panorama.hpp"
#include "real/render/shadow_fitting.hpp"

#include <glm/common.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/packing.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat3x4.hpp>
#include <glm/mat4x4.hpp>
#include <glm/matrix.hpp>
#include <glm/packing.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "d3d12.hpp"
#include "debug_layer.hpp"
#include "pipeline.hpp"
#include "tool_ui_backend.hpp"

namespace real::render {

namespace {

// See docs/adr/0011-presenting-to-the-window.md for these numbers and the format.
constexpr std::size_t kFramesInFlight = 2;
constexpr UINT kBackBufferCount = 3;
constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
// Flip-model swap chains reject sRGB formats, so the buffers are UNORM and the views that draw
// into them encode linear colour to sRGB.
constexpr DXGI_FORMAT kBackBufferViewFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
// The tool UI's colours are already sRGB-encoded, so it is drawn through views that write them as
// they are (docs/adr/0015-dear-imgui-for-the-tool-ui.md).
constexpr DXGI_FORMAT kToolUiViewFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
// A float depth buffer, which with reversed-Z keeps its precision far from the camera. It is
// cleared to 0, the depth of points infinitely far away (docs/math-conventions.md).
constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D32_FLOAT;
constexpr float kDepthClearValue = 0.0F;
// The scene is drawn into a high dynamic range target of this format, then tone mapped into the
// back buffer. Its 16-bit floats reach 65 504, which pre-exposure keeps the scene well below
// (docs/adr/0026-physically-based-shading-in-physical-light-units.md).
constexpr DXGI_FORMAT kHdrTargetFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
// The target is always cleared to transparent black, whatever the frame's clear colour, so that
// the clear takes the fast path for the value it was created with. An alpha of 0 marks where
// nothing is drawn; the tone map pass puts the frame's clear colour there.
constexpr std::array kHdrTargetClearColor{0.0F, 0.0F, 0.0F, 0.0F};
// Picking draws each drawable's object ID into an ID target of 32-bit unsigned integers, cleared to
// 0, which means none (docs/adr/0031-editing-scenes.md).
constexpr DXGI_FORMAT kIdTargetFormat = DXGI_FORMAT_R32_UINT;
constexpr std::array kIdTargetClearColor{0.0F, 0.0F, 0.0F, 0.0F};
// The selection outline marks selected drawables' pixels in a mask, 1 where one covers a pixel and
// 0 elsewhere, as it was cleared (docs/adr/0031-editing-scenes.md).
constexpr DXGI_FORMAT kSelectionMaskFormat = DXGI_FORMAT_R8_UNORM;
constexpr std::array kSelectionMaskClearColor{0.0F, 0.0F, 0.0F, 0.0F};
// The directional light's shadow map is a depth buffer that the mesh pipeline's pixel shader also
// samples, so its memory is typeless: written through a depth view, read through a float one. It
// is cleared to 0 like the camera's, which with reversed-Z means nothing blocks the light
// (docs/adr/0028-directional-light-shadows.md).
constexpr DXGI_FORMAT kShadowMapFormat = DXGI_FORMAT_R32_TYPELESS;
constexpr DXGI_FORMAT kShadowMapDepthFormat = DXGI_FORMAT_D32_FLOAT;
constexpr DXGI_FORMAT kShadowMapShaderFormat = DXGI_FORMAT_R32_FLOAT;
// The split sum's BRDF lookup table: two 16-bit floats per texel, the scale and the bias applied to
// F0, for N·V across and roughness down
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md).
constexpr DXGI_FORMAT kBrdfLookupTableFormat = DXGI_FORMAT_R16G16_FLOAT;
constexpr auto kBrdfLookupTableSide = static_cast<UINT>(detail::kBrdfLookupTableSize);
static_assert(kBrdfLookupTableSide % detail::kComputeGroupSize == 0,
              "the table's thread groups must cover it exactly");
// An environment's cubemaps (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md): six
// faces, each an array slice, of four 16-bit floats per texel, which hold up to 65 504.
constexpr DXGI_FORMAT kEnvironmentFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr UINT kCubeFaceCount = 6;
constexpr float kLargestHalf = 65'504.0F;
// The panorama is copied to the GPU as four 32-bit floats per pixel, which every GPU filters, and
// kept only while the environment is made from it.
constexpr DXGI_FORMAT kPanoramaFormat = DXGI_FORMAT_R32G32B32A32_FLOAT;
// The DSV heap holds the camera's depth buffer's view, then one view of each cascade's layer of the
// shadow map, nearest first.
constexpr UINT kDepthBufferViewIndex = 0;
constexpr UINT kFirstCascadeViewIndex = 1;
constexpr auto kCascadeLayerCount = static_cast<UINT>(kCascadeCount);
constexpr UINT kDepthStencilViewCount = kFirstCascadeViewIndex + kCascadeLayerCount;
// The RTV heap holds one sRGB view per back buffer, then one tool UI view per back buffer, then
// the high dynamic range target's view, then the ID target's, then the selection mask's.
constexpr UINT kHdrTargetViewIndex = 2 * kBackBufferCount;
constexpr UINT kIdTargetViewIndex = kHdrTargetViewIndex + 1;
constexpr UINT kSelectionMaskViewIndex = kIdTargetViewIndex + 1;
constexpr UINT kRenderTargetViewCount = kSelectionMaskViewIndex + 1;
// Each frame slot copies its picked pixel into its own part of one readback buffer, at an offset a
// copy from a texture may start at, in a row as long as such a copy's rows must be.
constexpr UINT64 kPickReadbackStride = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
constexpr UINT kPickReadbackRowPitch = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
static_assert(kPickReadbackRowPitch <= kPickReadbackStride);
// Each frame slot has two timestamp queries: one when the GPU starts the frame's commands, one
// when it has finished them.
constexpr UINT kTimestampsPerFrame = 2;

// A mesh's vertices are copied byte for byte into a structured buffer, which the vertex shader
// reads as its own Vertex struct (src/render/shaders/mesh.hlsl): three floats of position, three
// of normal, two of texture coordinate, then four of tangent, tightly packed.
static_assert(std::is_trivially_copyable_v<Vertex>);
static_assert(sizeof(Vertex) == 12 * sizeof(float));
static_assert(offsetof(Vertex, position) == 0);
static_assert(offsetof(Vertex, normal) == 3 * sizeof(float));
static_assert(offsetof(Vertex, uv) == 6 * sizeof(float));
static_assert(offsetof(Vertex, tangent) == 8 * sizeof(float));

// The root constants of one draw, which the shaders read as their own DrawConstants
// (src/render/shaders/mesh.hlsl). HLSL packs the column-major matrix as four 16-byte columns, as
// glm::mat4 is stored, and the row-major 3x4 one as three 16-byte rows, which worldFromLocal holds
// as its columns; then the base colour in the next 16-byte row, the scalars after it, four to a
// row, the emissive luminance with the normal scale in the row after, and the normal texture's
// index, the alpha cutoff and the object ID starting one more. See
// docs/adr/0014-camera-and-transforms-on-the-gpu.md.
struct DrawConstants {
    glm::mat4 clipFromLocal{1.0F};
    // The top three rows of the drawable's transform, each a column here.
    glm::mat3x4 worldFromLocal{1.0F};
    glm::vec4 baseColor{1.0F, 1.0F, 1.0F, 1.0F};
    std::uint32_t vertexBufferIndex = 0;
    std::uint32_t baseColorTextureIndex = 0;
    float metallic = 1.0F;
    float roughness = 1.0F;
    std::uint32_t metallicRoughnessTextureIndex = 0;
    std::uint32_t emissiveTextureIndex = 0;
    std::uint32_t occlusionTextureIndex = 0;
    float occlusionStrength = 1.0F;
    glm::vec3 emissive{0.0F, 0.0F, 0.0F};
    float normalScale = 1.0F;
    std::uint32_t normalTextureIndex = 0;
    float alphaCutoff = 0.5F;
    std::uint32_t objectId = 0;
};
static_assert(std::is_trivially_copyable_v<DrawConstants>);
static_assert(sizeof(DrawConstants) == 47 * sizeof(std::uint32_t));
static_assert(offsetof(DrawConstants, clipFromLocal) == 0);
static_assert(offsetof(DrawConstants, worldFromLocal) == 16 * sizeof(float));
static_assert(offsetof(DrawConstants, baseColor) == 28 * sizeof(float));
static_assert(offsetof(DrawConstants, vertexBufferIndex) == 32 * sizeof(float));
static_assert(offsetof(DrawConstants, baseColorTextureIndex) == 33 * sizeof(float));
static_assert(offsetof(DrawConstants, metallic) == 34 * sizeof(float));
static_assert(offsetof(DrawConstants, roughness) == 35 * sizeof(float));
static_assert(offsetof(DrawConstants, metallicRoughnessTextureIndex) == 36 * sizeof(float));
static_assert(offsetof(DrawConstants, emissiveTextureIndex) == 37 * sizeof(float));
static_assert(offsetof(DrawConstants, occlusionTextureIndex) == 38 * sizeof(float));
static_assert(offsetof(DrawConstants, occlusionStrength) == 39 * sizeof(float));
static_assert(offsetof(DrawConstants, emissive) == 40 * sizeof(float));
static_assert(offsetof(DrawConstants, normalScale) == 43 * sizeof(float));
static_assert(offsetof(DrawConstants, normalTextureIndex) == 44 * sizeof(float));
static_assert(offsetof(DrawConstants, alphaCutoff) == 45 * sizeof(float));
static_assert(offsetof(DrawConstants, objectId) == 46 * sizeof(float));
static_assert(sizeof(DrawConstants) / sizeof(std::uint32_t) == detail::kDrawConstantCount);

// The constants of one frame, which the pixel shader reads from a constant buffer as its own
// FrameConstants (src/render/shaders/mesh.hlsl): HLSL packs each column-major matrix of the array
// as four 16-byte columns, as glm::mat4 is stored, one after another; then each glm::vec4 fills a
// 16-byte row, each glm::vec3 shares a row with the float or integer after it, and each colour
// fills a row whose w is unused.
struct FrameConstants {
    // One per cascade, nearest first.
    std::array<glm::mat4, kCascadeCount> shadowClipFromWorld{};
    // Each cascade's far end and normal offset, in metres, in x, y, z and w, nearest first.
    glm::vec4 cascadeEnds{0.0F, 0.0F, 0.0F, 0.0F};
    glm::vec4 cascadeNormalOffsets{0.0F, 0.0F, 0.0F, 0.0F};
    glm::vec3 towardsLight{0.0F, 1.0F, 0.0F};
    float exposure = 1.0F;
    glm::vec4 lightIlluminance{0.0F, 0.0F, 0.0F, 0.0F};
    glm::vec4 skyLuminance{0.0F, 0.0F, 0.0F, 0.0F};
    glm::vec4 groundLuminance{0.0F, 0.0F, 0.0F, 0.0F};
    glm::vec3 cameraPosition{0.0F, 0.0F, 0.0F};
    std::uint32_t tintCascades = 0;
    glm::vec3 cameraForward{0.0F, 0.0F, -1.0F};
    std::uint32_t shadowsEnabled = 0;
    std::uint32_t shadowMapIndex = 0;
    float shadowFilterSpacing = 0.0F;
    std::uint32_t brdfLookupTableIndex = 0;
    // 1 if the environment lights the frame instead of the hemisphere ambient light, 0 if not.
    std::uint32_t environmentLights = 0;
    std::uint32_t environmentSpecularIndex = 0;
    std::uint32_t environmentIrradianceIndex = 0;
    // The cosine and the sine of the environment's yaw.
    glm::vec2 environmentYaw{1.0F, 0.0F};
};
// The cascades' ends and normal offsets each fill one float4.
static_assert(kCascadeCount == 4);
static_assert(std::is_trivially_copyable_v<FrameConstants>);
static_assert(offsetof(FrameConstants, shadowClipFromWorld) == 0);
static_assert(offsetof(FrameConstants, cascadeEnds) == 64 * sizeof(float));
static_assert(offsetof(FrameConstants, cascadeNormalOffsets) == 68 * sizeof(float));
static_assert(offsetof(FrameConstants, towardsLight) == 72 * sizeof(float));
static_assert(offsetof(FrameConstants, exposure) == 75 * sizeof(float));
static_assert(offsetof(FrameConstants, lightIlluminance) == 76 * sizeof(float));
static_assert(offsetof(FrameConstants, skyLuminance) == 80 * sizeof(float));
static_assert(offsetof(FrameConstants, groundLuminance) == 84 * sizeof(float));
static_assert(offsetof(FrameConstants, cameraPosition) == 88 * sizeof(float));
static_assert(offsetof(FrameConstants, tintCascades) == 91 * sizeof(float));
static_assert(offsetof(FrameConstants, cameraForward) == 92 * sizeof(float));
static_assert(offsetof(FrameConstants, shadowsEnabled) == 95 * sizeof(float));
static_assert(offsetof(FrameConstants, shadowMapIndex) == 96 * sizeof(float));
static_assert(offsetof(FrameConstants, shadowFilterSpacing) == 97 * sizeof(float));
static_assert(offsetof(FrameConstants, brdfLookupTableIndex) == 98 * sizeof(float));
static_assert(offsetof(FrameConstants, environmentLights) == 99 * sizeof(float));
static_assert(offsetof(FrameConstants, environmentSpecularIndex) == 100 * sizeof(float));
static_assert(offsetof(FrameConstants, environmentIrradianceIndex) == 101 * sizeof(float));
static_assert(offsetof(FrameConstants, environmentYaw) == 102 * sizeof(float));
static_assert(sizeof(FrameConstants) == 104 * sizeof(float));
// Each frame slot's constants start at a multiple of 256 bytes, as a constant buffer view needs.
constexpr UINT64 kFrameConstantsStride =
    (sizeof(FrameConstants) + D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT - 1) /
    D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT * D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;

// The root constants of the tone map pass, which its pixel shader reads as its own
// ToneMapConstants (src/render/shaders/tone_map.hlsl): the clear colour in one 16-byte row, then
// the integers.
struct ToneMapConstants {
    glm::vec4 clearColor{0.0F, 0.0F, 0.0F, 1.0F};
    std::uint32_t hdrTargetIndex = 0;
    std::uint32_t toneMapper = 0;
};
static_assert(std::is_trivially_copyable_v<ToneMapConstants>);
static_assert(offsetof(ToneMapConstants, clearColor) == 0);
static_assert(offsetof(ToneMapConstants, hdrTargetIndex) == 4 * sizeof(float));
static_assert(offsetof(ToneMapConstants, toneMapper) == 5 * sizeof(float));
static_assert(sizeof(ToneMapConstants) / sizeof(std::uint32_t) == detail::kToneMapConstantCount);
// The root constants of the background pass, which its pixel shader reads as its own
// BackgroundConstants (src/render/shaders/background.hlsl): the column-major matrix as four
// 16-byte columns, as glm::mat4 is stored, then the scalars.
struct BackgroundConstants {
    glm::mat4 environmentFromClip{1.0F};
    float exposure = 1.0F;
    std::uint32_t environmentIndex = 0;
};
static_assert(std::is_trivially_copyable_v<BackgroundConstants>);
static_assert(offsetof(BackgroundConstants, environmentFromClip) == 0);
static_assert(offsetof(BackgroundConstants, exposure) == 16 * sizeof(float));
static_assert(offsetof(BackgroundConstants, environmentIndex) == 17 * sizeof(float));
static_assert(sizeof(BackgroundConstants) / sizeof(std::uint32_t) ==
              detail::kBackgroundConstantCount);

// OutlineConstants (src/render/shaders/outline.hlsl): the colour fills the first three values of a
// 16-byte row, and the mask's index and the width follow it.
struct OutlineConstants {
    glm::vec3 color{0.0F, 0.0F, 0.0F};
    std::uint32_t maskIndex = 0;
    std::int32_t width = 0;
};
static_assert(std::is_trivially_copyable_v<OutlineConstants>);
static_assert(offsetof(OutlineConstants, color) == 0);
static_assert(offsetof(OutlineConstants, maskIndex) == 3 * sizeof(float));
static_assert(offsetof(OutlineConstants, width) == 4 * sizeof(float));
static_assert(sizeof(OutlineConstants) / sizeof(std::uint32_t) == detail::kOutlineConstantCount);

// The shader tells the tone mappers apart by these numbers.
static_assert(static_cast<std::uint32_t>(ToneMapper::PbrNeutral) == 0);
static_assert(static_cast<std::uint32_t>(ToneMapper::AgX) == 1);
static_assert(static_cast<std::uint32_t>(ToneMapper::None) == 2);

// How many descriptors of the shader heap are kept for meshes, textures and environments, after the
// tool UI's. Each mesh and texture holds one from its creation until the GPU is done with it, each
// environment three, and the default textures, the high dynamic range target, the shadow map and
// the BRDF lookup table each hold one for as long as the renderer exists. Making an environment or
// the table borrows more for a moment.
constexpr UINT kResourceDescriptorCount = 4096;

// A texture of sRGB-encoded colour is sampled through an sRGB format, which decodes it to linear
// (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md); one of linear numbers, such as
// metallic and roughness, through a plain one, which leaves them as they are.
DXGI_FORMAT textureFormat(ColorEncoding encoding) {
    return encoding == ColorEncoding::Srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
                                           : DXGI_FORMAT_R8G8B8A8_UNORM;
}

constexpr std::size_t kTextureBytesPerPixel = 4;

// How many levels a full mip chain has for a texture of the given size: one for each halving of
// its larger side, rounded down, until it reaches 1, and the largest level.
std::size_t mipCount(glm::ivec2 size) {
    std::size_t count = 1;
    for (int side = std::max(size.x, size.y); side > 1; side /= 2) {
        ++count;
    }
    return count;
}

// The size of the given mip level of a texture whose largest level has the given size.
glm::ivec2 mipSize(glm::ivec2 size, std::size_t level) {
    for (std::size_t index = 0; index < level; ++index) {
        size = glm::max(size / 2, glm::ivec2{1, 1});
    }
    return size;
}

} // namespace

namespace detail {

// The pipelines drawables are drawn with in one pass, one for each Coverage and Culling, indexed
// [coverage][culling] (docs/adr/0030-cut-out-and-transparent-materials.md).
using DrawablePipelines =
    std::array<std::array<ComPtr<ID3D12PipelineState>, kCullingCount>, kCoverageCount>;

// What one frame in flight needs for itself while the GPU may still be executing it.
struct FrameSlot {
    // Holds the memory the frame's commands were recorded into; it cannot be reset until the
    // GPU has finished them.
    ComPtr<ID3D12CommandAllocator> allocator;
    // The fence value signalled after the frame's commands; once the fence reaches it, the slot
    // is free again.
    UINT64 fenceValue = 0;
    // Whether the slot's previous frame wrote timestamps that have not been read yet.
    bool hasTimestamps = false;
    // Whether the slot's previous frame picked a pixel whose answer has not been reported yet, and
    // whether it copied that pixel into its part of the pick readback buffer. A pixel outside the
    // frame is not copied, and picks 0.
    bool hasPick = false;
    bool pickCopied = false;
};

// GPU memory a mesh, texture or environment holds, and the index in the shader heap of the view
// shaders read it through.
struct HeldResource {
    ComPtr<ID3D12Resource> resource;
    UINT descriptor = 0;
};

// What an environment holds on the GPU
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md): each cubemap, indexed by
// EnvironmentCube, in the shader-resource layout from creation on, and the cube view shaders sample
// it through.
struct EnvironmentState {
    // The renderer that made the environment, which frees what it holds.
    RendererState* owner = nullptr;
    std::array<HeldResource, 3> cubes;
};

// What a texture holds on the GPU (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md).
struct TextureState {
    // The renderer that made the texture, which frees what it holds.
    RendererState* owner = nullptr;
    // GPU memory holding every mip level, in the shader-resource layout from creation on.
    ComPtr<ID3D12Resource> texture;
    // The index in the shader heap of the view the pixel shader samples it through.
    UINT descriptor = 0;
    // What it holds, for checking that a material uses it where it fits.
    ColorEncoding encoding = ColorEncoding::Srgb;
};

// What a mesh holds on the GPU (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md).
struct MeshState {
    // The renderer that made the mesh, which frees what it holds.
    RendererState* owner = nullptr;
    // GPU memory holding the vertices, then the indices.
    ComPtr<ID3D12Resource> buffer;
    // Where the indices are in the buffer.
    D3D12_INDEX_BUFFER_VIEW indexView{};
    UINT indexCount = 0;
    // The index in the shader heap of the structured-buffer view of the vertices.
    UINT vertexDescriptor = 0;
    // The centre of the box around the vertices, in local space, along each axis halfway between
    // the least and the greatest coordinate: where a transparent drawable of the mesh is when
    // transparent drawables are sorted (docs/adr/0030-cut-out-and-transparent-materials.md).
    glm::vec3 boundsCentre{0.0F, 0.0F, 0.0F};
};

// A transparent drawable to draw, with how far it is from the camera along its line of sight, for
// sorting them farthest first.
struct SortedTransparent {
    const Drawable* drawable = nullptr;
    const MeshState* mesh = nullptr;
    float depth = 0.0F;
};

struct RendererState {
    RendererState() = default;
    RendererState(const RendererState&) = delete;
    RendererState& operator=(const RendererState&) = delete;
    RendererState(RendererState&&) = delete;
    RendererState& operator=(RendererState&&) = delete;
    ~RendererState();

    // Blocks until the GPU has finished all work submitted before the fence was told to signal
    // the value. On a removed device the fence reports every value as reached, so this cannot
    // hang.
    // The time it blocks is added to waitTime.
    void waitForFence(UINT64 value) {
        if (fence->GetCompletedValue() < value) {
            const auto start = std::chrono::steady_clock::now();
            // A null event makes the call block until the fence reaches the value.
            static_cast<void>(fence->SetEventOnCompletion(value, nullptr));
            waitTime += std::chrono::steady_clock::now() - start;
        }
    }

    // Declared first so that it is destroyed last, after every object that reports to it.
    DebugLayer debugLayer;
    const platform::Window* window = nullptr;
    ComPtr<IDXGIFactory6> factory;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    // The value the queue was last told to signal the fence with.
    UINT64 lastFenceValue = 0;

    ComPtr<IDXGISwapChain3> swapChain;
    glm::ivec2 swapChainSize{0, 0};
    std::array<ComPtr<ID3D12Resource>, kBackBufferCount> backBuffers;
    // Two render-target views per back buffer: first one sRGB view per back buffer, in the same
    // order, then one non-sRGB view per back buffer for the tool UI. Then the views of the high
    // dynamic range target, the ID target and the selection mask.
    ComPtr<ID3D12DescriptorHeap> rtvHeap;
    UINT rtvDescriptorSize = 0;
    // One depth buffer the size of the back buffers, shared by every frame: the queue runs frames
    // one after another, so no two use it at once. It stays in the depth-write layout.
    ComPtr<ID3D12Resource> depthBuffer;
    // Holds the depth buffer's view, then one view of each cascade's layer of the shadow map.
    ComPtr<ID3D12DescriptorHeap> dsvHeap;
    UINT dsvDescriptorSize = 0;
    // The high dynamic range target the scene is drawn into, the size of the back buffers and,
    // like the depth buffer, shared by every frame. Between frames it is in the render-target
    // layout; each frame moves it to the shader-resource layout for the tone map pass and back.
    ComPtr<ID3D12Resource> hdrTarget;
    // The index in the shader heap of the view the tone map pass reads it through. Held for as
    // long as the renderer exists, and rewritten when the target is recreated.
    UINT hdrTargetDescriptor = 0;
    // The ID target picking draws object IDs into, the size of the back buffers and shared by
    // every frame like the depth buffer. Between frames it is in the render-target layout; a frame
    // that picks moves it to the copy-source layout to copy its pixel out, and back.
    ComPtr<ID3D12Resource> idTarget;
    // One part per frame slot, kPickReadbackStride bytes apart, in memory the CPU reads, which a
    // frame that picks copies its pixel into. The CPU reads a slot's part once the GPU has finished
    // its frame.
    ComPtr<ID3D12Resource> pickReadback;
    // The selection mask the outline is drawn from, the size of the back buffers and shared by
    // every frame like the depth buffer. Between frames it is in the render-target layout; a frame
    // with a selected drawable moves it to the shader-resource layout for the outline pass, and
    // back.
    ComPtr<ID3D12Resource> selectionMask;
    // The index in the shader heap of the view the outline pass reads it through, held and
    // rewritten like hdrTargetDescriptor.
    UINT selectionMaskDescriptor = 0;
    // The directional light's shadow maps, one layer of an array per cascade, each shadowMapSize
    // texels square, kept for as long as the renderer exists. Between frames the array is in the
    // depth-write layout; a frame with shadows moves it to the shader-resource layout for the scene
    // and back.
    ComPtr<ID3D12Resource> shadowMap;
    int shadowMapSize = 0;
    // The index in the shader heap of the view the mesh pipeline samples every layer through.
    UINT shadowMapDescriptor = 0;
    // The BRDF lookup table, computed when the renderer is created and kept, in the
    // shader-resource layout, for as long as it exists.
    ComPtr<ID3D12Resource> brdfLookupTable;
    // The index in the shader heap of the view the mesh pipeline samples it through.
    UINT brdfLookupTableDescriptor = 0;
    // One FrameConstants per frame slot, kFrameConstantsStride bytes apart, in memory the CPU
    // writes and the GPU reads. A slot's are rewritten only once the GPU has finished its previous
    // frame. Mapped for as long as the buffer exists.
    ComPtr<ID3D12Resource> frameConstants;
    std::span<std::byte> frameConstantsMemory;

    std::array<FrameSlot, kFramesInFlight> frames;
    // The command list records the frames and the meshes' and textures' uploads.
    ComPtr<ID3D12GraphicsCommandList7> commandList;
    // Holds the memory of an upload's commands. Each upload waits until the GPU has finished, so
    // one is enough.
    ComPtr<ID3D12CommandAllocator> uploadAllocator;
    std::uint64_t frameNumber = 0;
    // How long the current renderFrame() or captureFrame() call has blocked so far, waiting for
    // the GPU or the display.
    std::chrono::nanoseconds waitTime{0};

    // kTimestampsPerFrame timestamp queries per frame slot, in slot order, and the readback buffer
    // the GPU copies their values into, in the same order, for the CPU to read once the slot's
    // frame has finished.
    ComPtr<ID3D12QueryHeap> timestampHeap;
    ComPtr<ID3D12Resource> timestampReadback;
    // How many timestamp ticks the queue counts per second.
    UINT64 timestampFrequency = 0;

    ComPtr<ID3D12RootSignature> rootSignature;
    // The drawables' pipelines in the scene and in the shadow pass.
    DrawablePipelines meshPipelines;
    DrawablePipelines shadowPipelines;
    // Transparent drawables' pipelines, indexed by the Face each draws; they cast no shadows.
    std::array<ComPtr<ID3D12PipelineState>, kFaceCount> transparentPipelines;
    // The pipelines picking draws object IDs with; transparent drawables use the opaque ones.
    DrawablePipelines pickPipelines;
    // The pipelines that draw selected drawables into the selection mask; transparent drawables use
    // the opaque ones.
    DrawablePipelines selectionMaskPipelines;
    // The frame's transparent drawables, sorted; kept between frames so that its memory is reused.
    std::vector<SortedTransparent> sortedTransparents;
    // The depth bias shadowPipelines were created with, part of their pipeline state.
    int shadowConstantDepthBias = 0;
    float shadowSlopeScaledDepthBias = 0.0F;
    ComPtr<ID3D12PipelineState> backgroundPipeline;
    ComPtr<ID3D12PipelineState> toneMapPipeline;
    ComPtr<ID3D12PipelineState> outlinePipeline;
    // The descriptors shaders find their resources through. The first kToolUiDescriptorCount
    // belong to the tool UI; the kResourceDescriptorCount after those to meshes and textures.
    ComPtr<ID3D12DescriptorHeap> shaderHeap;
    UINT shaderDescriptorSize = 0;
    // The meshes' and textures' descriptors that none holds, the next one to hand out last.
    std::vector<UINT> freeDescriptors;

    // A 1x1 white texture that a material without a texture samples, so that the shader needs no
    // branch. Held by the renderer itself, not counted in liveResourceCount.
    std::unique_ptr<TextureState> whiteTexture;
    // A 1x1 texture of (128, 128, 255), linear, that a material without a normal texture samples:
    // a normal along the mesh's own. Held like the white texture.
    std::unique_ptr<TextureState> flatNormalTexture;

    // How many meshes, textures and environments this renderer made still exist. Each one points
    // back at this state.
    std::size_t liveResourceCount = 0;
    // How many meshes, textures and environments this renderer has made, to name each one's GPU
    // memory.
    std::uint64_t meshesCreated = 0;
    std::uint64_t texturesCreated = 0;
    std::uint64_t environmentsCreated = 0;
    // GPU memory and a descriptor of a mesh, texture or environment after the application has
    // destroyed it, kept until the GPU has finished every frame that may draw with it: those that
    // were submitted before the fence was told to signal fenceValue.
    struct Retired {
        ComPtr<ID3D12Resource> resource;
        UINT descriptor = 0;
        UINT64 fenceValue = 0;
    };
    std::vector<Retired> retired;

    // Takes back what a destroyed mesh, texture or environment held, to free once the GPU is done
    // with it.
    void retire(std::span<HeldResource> held) noexcept {
        REAL_ASSERT(liveResourceCount > 0);
        --liveResourceCount;
        // Every frame that may draw with it was submitted before its destructor could run.
        for (HeldResource& piece : held) {
            retired.push_back({.resource = std::move(piece.resource),
                               .descriptor = piece.descriptor,
                               .fenceValue = lastFenceValue});
        }
    }

    // Frees the retired meshes, textures and environments the GPU has finished with, handing their
    // descriptors back.
    void freeFinishedResources() {
        const UINT64 completed = fence->GetCompletedValue();
        const auto finished = std::ranges::partition(
            retired, [completed](const Retired& entry) { return entry.fenceValue > completed; });
        for (const Retired& entry : finished) {
            freeDescriptors.push_back(entry.descriptor);
        }
        retired.erase(finished.begin(), finished.end());
    }

    // Only with RendererDesc::toolUi. Declared last, so that it shuts down first, while
    // everything it uses still exists.
    std::unique_ptr<ToolUiBackend> toolUi;
};

// The GPU may still be using what the renderer owns, and releasing an object the GPU is using is
// undefined behaviour. Signalling the fence after all submitted work and waiting for it ensures
// the GPU is done.
RendererState::~RendererState() {
    // A mesh, texture or environment that outlived its renderer would hand its memory back to a
    // renderer that is gone.
    REAL_ASSERT(liveResourceCount == 0, "every mesh, texture and environment must be destroyed "
                                        "before the renderer that made it");
    if (queue != nullptr && fence != nullptr) {
        ++lastFenceValue;
        if (const HRESULT result = queue->Signal(fence.Get(), lastFenceValue); FAILED(result)) {
            REAL_LOG_ERROR(Render, "could not signal the fence at shutdown: {}", describe(result));
        } else {
            waitForFence(lastFenceValue);
        }
    }
    if (device != nullptr) {
        if (const HRESULT reason = device->GetDeviceRemovedReason(); FAILED(reason)) {
            REAL_LOG_ERROR(Render, "the device had been removed: {}", describe(reason));
        }
    }
    debugLayer.logDxgiMessages();
}

} // namespace detail

namespace {

using detail::ComPtr;
using detail::describe;

// Builds with assertions enabled validate every Direct3D call; see debug_layer.hpp.
constexpr bool kValidate = REAL_ENABLE_ASSERTS != 0;

constexpr std::uint64_t kMebibyte = std::uint64_t{1024} * 1024;

// An adapter the operating system listed, with what it reported.
struct ProbedAdapter {
    AdapterCandidate candidate;
    ComPtr<IDXGIAdapter1> adapter;
    // Empty unless a device could be created; kept for the adapter that is chosen.
    ComPtr<ID3D12Device> device;
    // False for the adapters after the first suitable one, which are listed but never given a
    // device (see probeAdapters()).
    bool probed = false;
    std::uint64_t dedicatedVideoMemory = 0;
};

ApiVersion toApiVersion(D3D_FEATURE_LEVEL level) {
    const auto value = static_cast<int>(level);
    return {.major = (value >> 12) & 0xf, .minor = (value >> 8) & 0xf};
}

ApiVersion toApiVersion(D3D_SHADER_MODEL model) {
    const auto value = static_cast<int>(model);
    return {.major = (value >> 4) & 0xf, .minor = value & 0xf};
}

// Creates a device at Direct3D 12's lowest feature level, so that an adapter too old for the
// engine still reports what it supports and can be named in the log with its reasons.
void probe(ProbedAdapter& probed) {
    probed.probed = true;
    if (probed.candidate.software) {
        return;
    }
    ComPtr<ID3D12Device> device;
    if (const HRESULT result =
            D3D12CreateDevice(probed.adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
        FAILED(result)) {
        // A hardware adapter without any Direct3D 12 device usually means the runtime itself is
        // broken, for example the Agility SDK's DLLs are missing, so this is worth a warning.
        REAL_LOG_WARN(Render, "no Direct3D 12 device on {}: {}", probed.candidate.name,
                      describe(result));
        return;
    }
    CD3DX12FeatureSupport features;
    if (const HRESULT result = features.Init(device.Get()); FAILED(result)) {
        REAL_LOG_WARN(Render, "could not query the features of {}: {}", probed.candidate.name,
                      describe(result));
        return;
    }
    probed.candidate.capabilities = AdapterCapabilities{
        .featureLevel = toApiVersion(features.MaxSupportedFeatureLevel()),
        .shaderModel = toApiVersion(features.HighestShaderModel()),
        .resourceBindingTier = static_cast<int>(features.ResourceBindingTier()),
        .enhancedBarriers = features.EnhancedBarriersSupported() != FALSE,
    };
    probed.device = std::move(device);
}

// Lists the adapters in the operating system's high-performance order, probing each one up to the
// first that meets the baseline; the rest are listed, for the log, but not probed. Creating a
// device only to destroy it straight away can deadlock: NVIDIA's driver still compiles shaders for
// a new device on a background thread, which calls back into the Direct3D 12 runtime's shader
// cache while the destruction holds a lock the driver waits on. DXGI may also list one GPU twice,
// for example beside a virtual display adapter, so a later duplicate of the chosen GPU would be
// such a device. Returns nothing if DXGI could not list them.
std::optional<std::vector<ProbedAdapter>> probeAdapters(IDXGIFactory6& factory) {
    std::vector<ProbedAdapter> adapters;
    bool foundSuitable = false;
    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        const HRESULT result = factory.EnumAdapterByGpuPreference(
            index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
        if (result == DXGI_ERROR_NOT_FOUND) {
            return adapters;
        }
        if (FAILED(result)) {
            REAL_LOG_ERROR(Render, "EnumAdapterByGpuPreference failed: {}", describe(result));
            return std::nullopt;
        }

        DXGI_ADAPTER_DESC1 desc{};
        if (const HRESULT descResult = adapter->GetDesc1(&desc); FAILED(descResult)) {
            REAL_LOG_ERROR(Render, "IDXGIAdapter1::GetDesc1 failed: {}", describe(descResult));
            return std::nullopt;
        }
        ProbedAdapter& probed = adapters.emplace_back();
        // DXGI null-terminates the name inside its fixed-size array.
        probed.candidate.name = detail::toUtf8(std::wstring_view{
            std::ranges::begin(desc.Description), std::ranges::find(desc.Description, L'\0')});
        probed.candidate.software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        probed.adapter = std::move(adapter);
        probed.dedicatedVideoMemory = desc.DedicatedVideoMemory;
        if (!foundSuitable) {
            probe(probed);
            foundSuitable = unmetRequirements(probed.candidate).empty();
        }
    }
}

std::string joined(const std::vector<std::string>& reasons) {
    std::string result;
    for (const std::string& reason : reasons) {
        if (!result.empty()) {
            result += "; ";
        }
        result += reason;
    }
    return result;
}

// Every adapter considered, and why it was or was not used: at Info when none could be used, so
// the reasons are always there next to the failure, and at Debug otherwise.
void logAdapters(const std::vector<ProbedAdapter>& adapters, std::optional<std::size_t> chosen) {
    if (!chosen) {
        REAL_LOG_INFO(Render, "{} adapter(s) found, none meets the baseline", adapters.size());
    }
    for (std::size_t index = 0; index < adapters.size(); ++index) {
        const ProbedAdapter& adapter = adapters.at(index);
        const AdapterCandidate& candidate = adapter.candidate;
        std::string verdict;
        if (index == chosen) {
            verdict = "chosen";
        } else if (!adapter.probed) {
            verdict = "not checked, an earlier adapter is preferred";
        } else {
            verdict = joined(unmetRequirements(candidate));
        }
        if (chosen) {
            REAL_LOG_DEBUG(Render, "adapter {}: {}: {}", index, candidate.name, verdict);
        } else {
            REAL_LOG_INFO(Render, "adapter {}: {}: {}", index, candidate.name, verdict);
        }
    }
}

// The user-mode driver's version, such as 32.0.15.6094, as Windows' Device Manager shows it.
std::string driverVersion(IDXGIAdapter1& adapter) {
    LARGE_INTEGER version{};
    if (FAILED(adapter.CheckInterfaceSupport(__uuidof(IDXGIDevice), &version))) {
        return "unknown";
    }
    const auto high = static_cast<std::uint32_t>(version.HighPart);
    const auto low = static_cast<std::uint32_t>(version.LowPart);
    return std::format("{}.{}.{}.{}", high >> 16U, high & 0xffffU, low >> 16U, low & 0xffffU);
}

// Where the loaded Direct3D 12 runtime came from. Without the exports from real_use_agility_sdk(),
// Direct3D uses the operating system's runtime without saying so, and this is the only place that
// shows. (With the exports but without the DLLs, device creation fails instead.)
void logRuntime(ID3D12Device& device) {
    // Exported by the executable through real_use_agility_sdk(); see agility_sdk_exports.cpp.
    const auto* requested =
        reinterpret_cast<const UINT*>(GetProcAddress(GetModuleHandleW(nullptr), "D3D12SDKVersion"));

    std::optional<UINT> loaded;
    if (ComPtr<ID3D12DeviceConfiguration> configuration;
        SUCCEEDED(device.QueryInterface(IID_PPV_ARGS(&configuration)))) {
        loaded = configuration->GetDesc().SDKVersion;
    }

    std::wstring path(MAX_PATH, L'\0');
    const HMODULE core = GetModuleHandleW(L"D3D12Core.dll");
    path.resize(core == nullptr
                    ? 0
                    : GetModuleFileNameW(core, path.data(), static_cast<DWORD>(path.size())));
    const std::string corePath = path.empty() ? "an unknown location" : detail::toUtf8(path);
    const std::string loadedText = loaded ? std::to_string(*loaded) : "unknown";

    if (requested == nullptr) {
        REAL_LOG_WARN(Render,
                      "the executable does not export D3D12SDKVersion, so the operating system's "
                      "Direct3D 12 runtime is used; call real_use_agility_sdk() on its CMake "
                      "target");
    } else if (loaded != *requested) {
        REAL_LOG_WARN(Render,
                      "the executable asks for Agility SDK version {} but version {} was loaded "
                      "from {}; check the D3D12 folder next to the executable",
                      *requested, loadedText, corePath);
    }
    REAL_LOG_INFO(Render, "Direct3D 12 runtime: SDK version {} from {}", loadedText, corePath);
}

std::expected<void, Error> createQueue(detail::RendererState& state) {
    const D3D12_COMMAND_QUEUE_DESC queueDesc{
        .Type = D3D12_COMMAND_LIST_TYPE_DIRECT,
        .Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL,
        .Flags = D3D12_COMMAND_QUEUE_FLAG_NONE,
        .NodeMask = 0,
    };
    if (const HRESULT result =
            state.device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&state.queue));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateCommandQueue failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    if (const HRESULT result = state.device->CreateFence(
            state.lastFenceValue, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&state.fence));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateFence failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    // The names appear in debug-layer messages and in PIX.
    state.queue->SetName(L"direct queue");
    state.fence->SetName(L"frame fence");
    return {};
}

// Direct3D reports device removal through whichever call happens to notice it, so a failed call
// is checked against the device before it is reported as the given error.
Error failure(detail::RendererState& state, std::string_view call, HRESULT result,
              Error otherwise) {
    if (FAILED(state.device->GetDeviceRemovedReason())) {
        detail::logDeviceRemoval(*state.device.Get());
        return Error::DeviceLost;
    }
    REAL_LOG_ERROR(Render, "{} failed: {}", call, describe(result));
    return otherwise;
}

Error frameFailure(detail::RendererState& state, std::string_view call, HRESULT result) {
    return failure(state, call, result, Error::FrameFailed);
}

// The timestamp queries that measure each frame's GPU time, and the buffer they are read through.
std::expected<void, Error> createTimestampResources(detail::RendererState& state) {
    if (const HRESULT result = state.queue->GetTimestampFrequency(&state.timestampFrequency);
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "GetTimestampFrequency failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    constexpr UINT kQueryCount = static_cast<UINT>(kFramesInFlight) * kTimestampsPerFrame;
    const D3D12_QUERY_HEAP_DESC heapDesc{
        .Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP,
        .Count = kQueryCount,
        .NodeMask = 0,
    };
    if (const HRESULT result =
            state.device->CreateQueryHeap(&heapDesc, IID_PPV_ARGS(&state.timestampHeap));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateQueryHeap failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    state.timestampHeap->SetName(L"frame timestamps");

    const D3D12_HEAP_PROPERTIES heap{
        .Type = D3D12_HEAP_TYPE_READBACK,
        .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
        .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
        .CreationNodeMask = 0,
        .VisibleNodeMask = 0,
    };
    const D3D12_RESOURCE_DESC bufferDesc{
        .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
        .Alignment = 0,
        .Width = sizeof(UINT64) * kQueryCount,
        .Height = 1,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = DXGI_FORMAT_UNKNOWN,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
        .Flags = D3D12_RESOURCE_FLAG_NONE,
    };
    // A buffer in a readback heap must be created ready to be copied into.
    if (const HRESULT result = state.device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &bufferDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
            IID_PPV_ARGS(&state.timestampReadback));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateCommittedResource failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    state.timestampReadback->SetName(L"frame timestamps readback");
    return {};
}

std::expected<void, Error> createFrameResources(detail::RendererState& state) {
    for (std::size_t index = 0; index < state.frames.size(); ++index) {
        ComPtr<ID3D12CommandAllocator>& allocator = state.frames.at(index).allocator;
        if (const HRESULT result = state.device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator));
            FAILED(result)) {
            REAL_LOG_ERROR(Render, "CreateCommandAllocator failed: {}", describe(result));
            return std::unexpected(Error::DeviceCreationFailed);
        }
        allocator->SetName(std::format(L"frame {} command allocator", index).c_str());
    }
    if (const HRESULT result = state.device->CreateCommandAllocator(
            D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&state.uploadAllocator));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateCommandAllocator failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    state.uploadAllocator->SetName(L"upload command allocator");

    // ID3D12Device4::CreateCommandList1 creates the list closed, ready for its first Reset, and
    // version 7 of the list records Enhanced Barriers (docs/adr/0007-direct3d-12-on-windows.md).
    ComPtr<ID3D12Device4> device4;
    if (const HRESULT result = state.device.As(&device4); FAILED(result)) {
        REAL_LOG_ERROR(Render, "ID3D12Device4 is not available: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    if (const HRESULT result = device4->CreateCommandList1(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                           D3D12_COMMAND_LIST_FLAG_NONE,
                                                           IID_PPV_ARGS(&state.commandList));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateCommandList1 failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }
    state.commandList->SetName(L"frame command list");
    return createTimestampResources(state);
}

// The render-target view at the given index of the RTV heap.
D3D12_CPU_DESCRIPTOR_HANDLE rtvAt(const detail::RendererState& state, UINT index) {
    D3D12_CPU_DESCRIPTOR_HANDLE view = state.rtvHeap->GetCPUDescriptorHandleForHeapStart();
    view.ptr += static_cast<SIZE_T>(index) * state.rtvDescriptorSize;
    return view;
}

// The depth-stencil view at the given index of the DSV heap.
D3D12_CPU_DESCRIPTOR_HANDLE dsvAt(const detail::RendererState& state, UINT index) {
    D3D12_CPU_DESCRIPTOR_HANDLE view = state.dsvHeap->GetCPUDescriptorHandleForHeapStart();
    view.ptr += static_cast<SIZE_T>(index) * state.dsvDescriptorSize;
    return view;
}

// Gets the swap chain's buffers and creates their render-target views.
std::expected<void, HRESULT> createBackBufferViews(detail::RendererState& state) {
    for (UINT index = 0; index < kBackBufferCount; ++index) {
        ComPtr<ID3D12Resource>& buffer = state.backBuffers.at(index);
        if (const HRESULT result = state.swapChain->GetBuffer(index, IID_PPV_ARGS(&buffer));
            FAILED(result)) {
            return std::unexpected(result);
        }
        buffer->SetName(std::format(L"back buffer {}", index).c_str());
        D3D12_RENDER_TARGET_VIEW_DESC viewDesc{
            .Format = kBackBufferViewFormat,
            .ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MipSlice = 0, .PlaneSlice = 0},
        };
        state.device->CreateRenderTargetView(buffer.Get(), &viewDesc, rtvAt(state, index));
        viewDesc.Format = kToolUiViewFormat;
        state.device->CreateRenderTargetView(buffer.Get(), &viewDesc,
                                             rtvAt(state, kBackBufferCount + index));
    }
    return {};
}

// Creates a depth buffer of the given size and its view, replacing any earlier one. The GPU must
// have finished with the earlier one.
std::expected<void, HRESULT> createDepthBuffer(detail::RendererState& state, glm::ivec2 size) {
    const D3D12_HEAP_PROPERTIES heap{
        .Type = D3D12_HEAP_TYPE_DEFAULT,
        .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
        .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
        .CreationNodeMask = 0,
        .VisibleNodeMask = 0,
    };
    const D3D12_RESOURCE_DESC desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Alignment = 0,
        .Width = static_cast<UINT64>(size.x),
        .Height = static_cast<UINT>(size.y),
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = kDepthFormat,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
        // No shader reads it, which lets the driver compress it more.
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE,
    };
    // Clearing to the value the resource was created for is the fast path.
    const D3D12_CLEAR_VALUE clearValue{
        .Format = kDepthFormat,
        .DepthStencil = {.Depth = kDepthClearValue, .Stencil = 0},
    };
    // Created in the depth-write layout and never moved out of it, so it needs no barriers.
    ComPtr<ID3D12Resource> buffer;
    if (const HRESULT result = state.device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_DEPTH_WRITE, &clearValue,
            IID_PPV_ARGS(&buffer));
        FAILED(result)) {
        return std::unexpected(result);
    }
    buffer->SetName(L"depth buffer");

    const D3D12_DEPTH_STENCIL_VIEW_DESC viewDesc{
        .Format = kDepthFormat,
        .ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D,
        .Flags = D3D12_DSV_FLAG_NONE,
        .Texture2D = {.MipSlice = 0},
    };
    state.device->CreateDepthStencilView(buffer.Get(), &viewDesc,
                                         dsvAt(state, kDepthBufferViewIndex));
    state.depthBuffer = std::move(buffer);
    return {};
}

// The shader heap's descriptor at the given index, for the CPU to write a view into.
D3D12_CPU_DESCRIPTOR_HANDLE shaderDescriptorAt(const detail::RendererState& state, UINT index) {
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor = state.shaderHeap->GetCPUDescriptorHandleForHeapStart();
    descriptor.ptr += static_cast<SIZE_T>(index) * state.shaderDescriptorSize;
    return descriptor;
}

// Creates a texture of the given size and format that can be drawn into, in the render-target
// layout, cleared fastest to the given colour, and named.
std::expected<ComPtr<ID3D12Resource>, HRESULT>
createRenderTarget(detail::RendererState& state, glm::ivec2 size, DXGI_FORMAT format,
                   const std::array<float, 4>& clearColor, const wchar_t* name) {
    // Enhanced Barriers' creation call, which takes a layout rather than a legacy state
    // (docs/adr/0007-direct3d-12-on-windows.md).
    ComPtr<ID3D12Device10> device10;
    if (const HRESULT result = state.device.As(&device10); FAILED(result)) {
        return std::unexpected(result);
    }
    const D3D12_HEAP_PROPERTIES heap{
        .Type = D3D12_HEAP_TYPE_DEFAULT,
        .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
        .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
        .CreationNodeMask = 0,
        .VisibleNodeMask = 0,
    };
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Alignment = 0,
        .Width = static_cast<UINT64>(size.x),
        .Height = static_cast<UINT>(size.y),
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = format,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
        .SamplerFeedbackMipRegion = {.Width = 0, .Height = 0, .Depth = 0},
    };
    // Clearing to another value than the one given here is a validation warning.
    const D3D12_CLEAR_VALUE clearValue{
        .Format = format,
        .Color = {clearColor.at(0), clearColor.at(1), clearColor.at(2), clearColor.at(3)},
    };
    ComPtr<ID3D12Resource> target;
    if (const HRESULT result = device10->CreateCommittedResource3(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_BARRIER_LAYOUT_RENDER_TARGET, &clearValue,
            nullptr, 0, nullptr, IID_PPV_ARGS(&target));
        FAILED(result)) {
        return std::unexpected(result);
    }
    target->SetName(name);
    return target;
}

// Writes the render-target view of a single-level texture of the given format into the RTV heap at
// the given index.
void createRenderTargetView(detail::RendererState& state, ID3D12Resource& target,
                            DXGI_FORMAT format, UINT viewIndex) {
    const D3D12_RENDER_TARGET_VIEW_DESC view{
        .Format = format,
        .ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MipSlice = 0, .PlaneSlice = 0},
    };
    state.device->CreateRenderTargetView(&target, &view, rtvAt(state, viewIndex));
}

// Writes the shader-resource view of a single-level texture of the given format into the shader
// heap at the given index.
void createTargetShaderView(detail::RendererState& state, ID3D12Resource& target,
                            DXGI_FORMAT format, UINT descriptor) {
    const D3D12_SHADER_RESOURCE_VIEW_DESC view{
        .Format = format,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {.MostDetailedMip = 0,
                      .MipLevels = 1,
                      .PlaneSlice = 0,
                      .ResourceMinLODClamp = 0.0F},
    };
    state.device->CreateShaderResourceView(&target, &view, shaderDescriptorAt(state, descriptor));
}

// Creates a high dynamic range target of the given size, with its render-target view and the
// view the tone map pass reads it through, replacing any earlier one. The GPU must have finished
// with the earlier one.
std::expected<void, HRESULT> createHdrTarget(detail::RendererState& state, glm::ivec2 size) {
    auto target =
        createRenderTarget(state, size, kHdrTargetFormat, kHdrTargetClearColor, L"hdr target");
    if (!target) {
        return std::unexpected(target.error());
    }
    createRenderTargetView(state, *target->Get(), kHdrTargetFormat, kHdrTargetViewIndex);
    createTargetShaderView(state, *target->Get(), kHdrTargetFormat, state.hdrTargetDescriptor);
    state.hdrTarget = std::move(*target);
    return {};
}

// Creates an ID target of the given size and its render-target view, replacing any earlier one.
// The GPU must have finished with the earlier one.
std::expected<void, HRESULT> createIdTarget(detail::RendererState& state, glm::ivec2 size) {
    auto target =
        createRenderTarget(state, size, kIdTargetFormat, kIdTargetClearColor, L"id target");
    if (!target) {
        return std::unexpected(target.error());
    }
    createRenderTargetView(state, *target->Get(), kIdTargetFormat, kIdTargetViewIndex);
    state.idTarget = std::move(*target);
    return {};
}

// Creates a selection mask of the given size, with its render-target view and the view the outline
// pass reads it through, replacing any earlier one. The GPU must have finished with the earlier
// one.
std::expected<void, HRESULT> createSelectionMask(detail::RendererState& state, glm::ivec2 size) {
    auto mask = createRenderTarget(state, size, kSelectionMaskFormat, kSelectionMaskClearColor,
                                   L"selection mask");
    if (!mask) {
        return std::unexpected(mask.error());
    }
    createRenderTargetView(state, *mask->Get(), kSelectionMaskFormat, kSelectionMaskViewIndex);
    createTargetShaderView(state, *mask->Get(), kSelectionMaskFormat,
                           state.selectionMaskDescriptor);
    state.selectionMask = std::move(*mask);
    return {};
}

// Creates the directional light's shadow maps, one layer of an array per cascade, each size texels
// square, with a view of each layer the shadow pass draws into it through and the view of the whole
// array the mesh pipeline samples it through. Fails with PipelineCreationFailed, as it is part of
// what drawing needs.
std::expected<void, Error> createShadowMap(detail::RendererState& state, int size) {
    // Enhanced Barriers' creation call, which takes a layout rather than a legacy state
    // (docs/adr/0007-direct3d-12-on-windows.md).
    ComPtr<ID3D12Device10> device10;
    if (const HRESULT result = state.device.As(&device10); FAILED(result)) {
        REAL_LOG_ERROR(Render, "ID3D12Device10 is not available: {}", describe(result));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    const D3D12_HEAP_PROPERTIES heap{
        .Type = D3D12_HEAP_TYPE_DEFAULT,
        .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
        .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
        .CreationNodeMask = 0,
        .VisibleNodeMask = 0,
    };
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Alignment = 0,
        .Width = static_cast<UINT64>(size),
        .Height = static_cast<UINT>(size),
        .DepthOrArraySize = static_cast<UINT16>(kCascadeLayerCount),
        .MipLevels = 1,
        .Format = kShadowMapFormat,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,
        .SamplerFeedbackMipRegion = {.Width = 0, .Height = 0, .Depth = 0},
    };
    // Clearing to the value the resource was created for is the fast path.
    const D3D12_CLEAR_VALUE clearValue{
        .Format = kShadowMapDepthFormat,
        .DepthStencil = {.Depth = kDepthClearValue, .Stencil = 0},
    };
    ComPtr<ID3D12Resource> shadowMap;
    if (const HRESULT result = device10->CreateCommittedResource3(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE,
            &clearValue, nullptr, 0, nullptr, IID_PPV_ARGS(&shadowMap));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "could not create the shadow map: {}", describe(result));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    shadowMap->SetName(L"shadow map");

    for (UINT cascade = 0; cascade < kCascadeLayerCount; ++cascade) {
        const D3D12_DEPTH_STENCIL_VIEW_DESC depthView{
            .Format = kShadowMapDepthFormat,
            .ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY,
            .Flags = D3D12_DSV_FLAG_NONE,
            .Texture2DArray = {.MipSlice = 0, .FirstArraySlice = cascade, .ArraySize = 1},
        };
        state.device->CreateDepthStencilView(shadowMap.Get(), &depthView,
                                             dsvAt(state, kFirstCascadeViewIndex + cascade));
    }
    const D3D12_SHADER_RESOURCE_VIEW_DESC shaderView{
        .Format = kShadowMapShaderFormat,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2DArray = {.MostDetailedMip = 0,
                           .MipLevels = 1,
                           .FirstArraySlice = 0,
                           .ArraySize = kCascadeLayerCount,
                           .PlaneSlice = 0,
                           .ResourceMinLODClamp = 0.0F},
    };
    state.device->CreateShaderResourceView(shadowMap.Get(), &shaderView,
                                           shaderDescriptorAt(state, state.shadowMapDescriptor));
    state.shadowMap = std::move(shadowMap);
    state.shadowMapSize = size;
    return {};
}

std::expected<void, Error> createSwapChain(detail::RendererState& state) {
    auto* const hwnd = static_cast<HWND>(state.window->nativeHandle());
    if (hwnd == nullptr) {
        REAL_LOG_ERROR(Render, "the window has no operating-system window to present to; SDL's "
                               "offscreen video driver has none");
        return std::unexpected(Error::SwapChainCreationFailed);
    }

    // A swap chain cannot have zero size. If the window has no pixels yet, the first frame in
    // which it has some resizes the swap chain to them.
    state.swapChainSize = glm::max(state.window->pixelSize(), glm::ivec2{1, 1});
    const DXGI_SWAP_CHAIN_DESC1 desc{
        .Width = static_cast<UINT>(state.swapChainSize.x),
        .Height = static_cast<UINT>(state.swapChainSize.y),
        .Format = kBackBufferFormat,
        .Stereo = FALSE,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
        .BufferCount = kBackBufferCount,
        .Scaling = DXGI_SCALING_STRETCH,
        .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD,
        .AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED,
        .Flags = 0,
    };
    // Direct3D 12 presents through the queue, not the device.
    ComPtr<IDXGISwapChain1> swapChain;
    if (const HRESULT result = state.factory->CreateSwapChainForHwnd(state.queue.Get(), hwnd, &desc,
                                                                     nullptr, nullptr, &swapChain);
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateSwapChainForHwnd failed: {}", describe(result));
        return std::unexpected(Error::SwapChainCreationFailed);
    }
    if (const HRESULT result = swapChain.As(&state.swapChain); FAILED(result)) {
        REAL_LOG_ERROR(Render, "IDXGISwapChain3 is not available: {}", describe(result));
        return std::unexpected(Error::SwapChainCreationFailed);
    }
    // DXGI's own Alt+Enter fullscreen toggle would fight SDL, which owns the window.
    if (const HRESULT result = state.factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
        FAILED(result)) {
        REAL_LOG_WARN(Render, "could not turn off DXGI's Alt+Enter: {}", describe(result));
    }

    const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{
        .Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
        .NumDescriptors = kRenderTargetViewCount,
        .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
        .NodeMask = 0,
    };
    if (const HRESULT result =
            state.device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&state.rtvHeap));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateDescriptorHeap failed: {}", describe(result));
        return std::unexpected(Error::SwapChainCreationFailed);
    }
    state.rtvHeap->SetName(L"back buffer views");
    state.rtvDescriptorSize =
        state.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    if (auto views = createBackBufferViews(state); !views) {
        REAL_LOG_ERROR(Render, "IDXGISwapChain::GetBuffer failed: {}", describe(views.error()));
        return std::unexpected(Error::SwapChainCreationFailed);
    }

    const D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{
        .Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
        .NumDescriptors = kDepthStencilViewCount,
        .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
        .NodeMask = 0,
    };
    if (const HRESULT result =
            state.device->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&state.dsvHeap));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateDescriptorHeap failed: {}", describe(result));
        return std::unexpected(Error::SwapChainCreationFailed);
    }
    state.dsvHeap->SetName(L"depth buffer views");
    state.dsvDescriptorSize =
        state.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    if (auto depth = createDepthBuffer(state, state.swapChainSize); !depth) {
        REAL_LOG_ERROR(Render, "could not create the depth buffer: {}", describe(depth.error()));
        return std::unexpected(Error::SwapChainCreationFailed);
    }
    REAL_LOG_INFO(Render, "swap chain: {}x{} pixels, {} buffers", state.swapChainSize.x,
                  state.swapChainSize.y, kBackBufferCount);
    return {};
}

constexpr std::array kCoverages{detail::Coverage::Ignored, detail::Coverage::CutOut};
static_assert(kCoverages.size() == detail::kCoverageCount);
constexpr std::array kCullings{detail::Culling::BackFaces, detail::Culling::None};
static_assert(kCullings.size() == detail::kCullingCount);

// The pipeline in the table for a coverage and a culling.
ComPtr<ID3D12PipelineState>& pipelineAt(detail::DrawablePipelines& pipelines,
                                        detail::Coverage coverage, detail::Culling culling) {
    return pipelines.at(static_cast<std::size_t>(coverage)).at(static_cast<std::size_t>(culling));
}

// The pipeline in the table that draws an opaque or cut-out material: a cut-out one's discards
// where its coverage is below its cutoff, and a double-sided one's culls none of its triangles
// (docs/adr/0030-cut-out-and-transparent-materials.md). Transparent materials have pipelines of
// their own.
ID3D12PipelineState* pipelineFor(const detail::DrawablePipelines& pipelines,
                                 const Material& material) {
    REAL_ASSERT(material.alphaMode != AlphaMode::Transparent,
                "transparent materials are drawn with the transparent pipelines");
    const detail::Coverage coverage = material.alphaMode == AlphaMode::Cutout
                                          ? detail::Coverage::CutOut
                                          : detail::Coverage::Ignored;
    const detail::Culling culling =
        material.doubleSided ? detail::Culling::None : detail::Culling::BackFaces;
    return pipelines.at(static_cast<std::size_t>(coverage))
        .at(static_cast<std::size_t>(culling))
        .Get();
}

// A table of pipelines, one for each Coverage and Culling, each made by create(coverage, culling),
// which returns what the pipeline functions in pipeline.hpp return. Fails as the first that fails.
template <typename Create>
std::expected<detail::DrawablePipelines, Error> createDrawablePipelines(const Create& create) {
    detail::DrawablePipelines pipelines;
    for (const detail::Coverage coverage : kCoverages) {
        for (const detail::Culling culling : kCullings) {
            auto pipeline = create(coverage, culling);
            if (!pipeline) {
                return std::unexpected(pipeline.error());
            }
            pipelineAt(pipelines, coverage, culling) = std::move(*pipeline);
        }
    }
    return pipelines;
}

// The shadow pipelines, one for each Coverage and Culling, with the shadows' depth bias.
std::expected<detail::DrawablePipelines, Error>
createShadowPipelines(const detail::RendererState& state, const Shadows& shadows) {
    return createDrawablePipelines(
        [&state, &shadows](detail::Coverage coverage, detail::Culling culling) {
            return detail::createShadowPipeline(
                *state.device.Get(), *state.rootSignature.Get(), kShadowMapDepthFormat, coverage,
                culling, shadows.constantDepthBias, shadows.slopeScaledDepthBias);
        });
}

// The root signature, the pipelines, and the descriptor heap shaders read through. See
// docs/adr/0013-drawing-the-first-triangle.md.
std::expected<void, Error> createDrawingResources(detail::RendererState& state) {
    auto rootSignature = detail::createRootSignature(*state.device.Get());
    if (!rootSignature) {
        return std::unexpected(rootSignature.error());
    }
    state.rootSignature = std::move(*rootSignature);

    ID3D12Device& device = *state.device.Get();
    ID3D12RootSignature& signature = *state.rootSignature.Get();
    auto meshPipelines = createDrawablePipelines(
        [&device, &signature](detail::Coverage coverage, detail::Culling culling) {
            return detail::createMeshPipeline(device, signature, kHdrTargetFormat, kDepthFormat,
                                              coverage, culling);
        });
    if (!meshPipelines) {
        return std::unexpected(meshPipelines.error());
    }
    state.meshPipelines = std::move(*meshPipelines);
    for (const detail::Face face : {detail::Face::Front, detail::Face::Back}) {
        auto pipeline = detail::createTransparentPipeline(device, signature, kHdrTargetFormat,
                                                          kDepthFormat, face);
        if (!pipeline) {
            return std::unexpected(pipeline.error());
        }
        state.transparentPipelines.at(static_cast<std::size_t>(face)) = std::move(*pipeline);
    }
    // Created with the default bias; the first frame with another recreates them.
    constexpr Shadows kDefaultShadows{};
    auto shadowPipelines = createShadowPipelines(state, kDefaultShadows);
    if (!shadowPipelines) {
        return std::unexpected(shadowPipelines.error());
    }
    state.shadowPipelines = std::move(*shadowPipelines);
    state.shadowConstantDepthBias = kDefaultShadows.constantDepthBias;
    state.shadowSlopeScaledDepthBias = kDefaultShadows.slopeScaledDepthBias;
    auto backgroundPipeline =
        detail::createBackgroundPipeline(device, signature, kHdrTargetFormat, kDepthFormat);
    if (!backgroundPipeline) {
        return std::unexpected(backgroundPipeline.error());
    }
    state.backgroundPipeline = std::move(*backgroundPipeline);
    auto pickPipelines = createDrawablePipelines(
        [&device, &signature](detail::Coverage coverage, detail::Culling culling) {
            return detail::createPickPipeline(device, signature, kIdTargetFormat, kDepthFormat,
                                              coverage, culling);
        });
    if (!pickPipelines) {
        return std::unexpected(pickPipelines.error());
    }
    state.pickPipelines = std::move(*pickPipelines);
    auto maskPipelines = createDrawablePipelines(
        [&device, &signature](detail::Coverage coverage, detail::Culling culling) {
            return detail::createSelectionMaskPipeline(device, signature, kSelectionMaskFormat,
                                                       coverage, culling);
        });
    if (!maskPipelines) {
        return std::unexpected(maskPipelines.error());
    }
    state.selectionMaskPipelines = std::move(*maskPipelines);
    auto toneMapPipeline = detail::createToneMapPipeline(device, signature, kBackBufferViewFormat);
    if (!toneMapPipeline) {
        return std::unexpected(toneMapPipeline.error());
    }
    state.toneMapPipeline = std::move(*toneMapPipeline);
    auto outlinePipeline = detail::createOutlinePipeline(device, signature, kBackBufferViewFormat);
    if (!outlinePipeline) {
        return std::unexpected(outlinePipeline.error());
    }
    state.outlinePipeline = std::move(*outlinePipeline);

    // Shader-visible, so that the GPU can read it while executing commands, not only the CPU
    // while recording them.
    const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{
        .Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
        .NumDescriptors = detail::kToolUiDescriptorCount + kResourceDescriptorCount,
        .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
        .NodeMask = 0,
    };
    if (const HRESULT result =
            state.device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&state.shaderHeap));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateDescriptorHeap failed: {}", describe(result));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    state.shaderHeap->SetName(L"shader descriptors");
    state.shaderDescriptorSize =
        state.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    state.freeDescriptors.reserve(kResourceDescriptorCount);
    for (UINT offset = kResourceDescriptorCount; offset > 0; --offset) {
        state.freeDescriptors.push_back(detail::kToolUiDescriptorCount + offset - 1);
    }
    // The first free descriptors; the heap was just created, so there are some.
    state.hdrTargetDescriptor = state.freeDescriptors.back();
    state.freeDescriptors.pop_back();
    state.shadowMapDescriptor = state.freeDescriptors.back();
    state.freeDescriptors.pop_back();
    state.selectionMaskDescriptor = state.freeDescriptors.back();
    state.freeDescriptors.pop_back();
    return {};
}

// ResizeBuffers needs every reference to the old buffers released and the GPU done with them.
// The depth buffer, the high dynamic range target, the ID target and the selection mask follow the
// back buffers' size.
std::expected<void, Error> resizeSwapChain(detail::RendererState& state, glm::ivec2 pixelSize) {
    state.waitForFence(state.lastFenceValue);
    for (ComPtr<ID3D12Resource>& buffer : state.backBuffers) {
        buffer.Reset();
    }
    state.depthBuffer.Reset();
    state.hdrTarget.Reset();
    state.idTarget.Reset();
    state.selectionMask.Reset();
    if (const HRESULT result =
            state.swapChain->ResizeBuffers(0, static_cast<UINT>(pixelSize.x),
                                           static_cast<UINT>(pixelSize.y), DXGI_FORMAT_UNKNOWN, 0);
        FAILED(result)) {
        const Error error = frameFailure(state, "IDXGISwapChain::ResizeBuffers", result);
        return std::unexpected(error == Error::DeviceLost ? error : Error::SwapChainCreationFailed);
    }
    if (auto views = createBackBufferViews(state); !views) {
        const Error error = frameFailure(state, "IDXGISwapChain::GetBuffer", views.error());
        return std::unexpected(error == Error::DeviceLost ? error : Error::SwapChainCreationFailed);
    }
    if (auto depth = createDepthBuffer(state, pixelSize); !depth) {
        const Error error = frameFailure(state, "CreateCommittedResource", depth.error());
        return std::unexpected(error == Error::DeviceLost ? error : Error::SwapChainCreationFailed);
    }
    if (auto hdr = createHdrTarget(state, pixelSize); !hdr) {
        const Error error = frameFailure(state, "CreateCommittedResource3", hdr.error());
        return std::unexpected(error == Error::DeviceLost ? error : Error::SwapChainCreationFailed);
    }
    if (auto ids = createIdTarget(state, pixelSize); !ids) {
        const Error error = frameFailure(state, "CreateCommittedResource3", ids.error());
        return std::unexpected(error == Error::DeviceLost ? error : Error::SwapChainCreationFailed);
    }
    if (auto mask = createSelectionMask(state, pixelSize); !mask) {
        const Error error = frameFailure(state, "CreateCommittedResource3", mask.error());
        return std::unexpected(error == Error::DeviceLost ? error : Error::SwapChainCreationFailed);
    }
    state.swapChainSize = pixelSize;
    REAL_LOG_DEBUG(Render, "swap chain resized to {}x{} pixels", pixelSize.x, pixelSize.y);
    return {};
}

// How a back buffer or the high dynamic range target is being used at one point of a frame.
// Enhanced Barriers state what the GPU must finish before a change of use (sync and access) as
// well as the layout change.
struct TextureUse {
    D3D12_BARRIER_SYNC sync;
    D3D12_BARRIER_ACCESS access;
    D3D12_BARRIER_LAYOUT layout;
};

// Between frames a back buffer is in the layout the display reads (PRESENT, which is COMMON).
constexpr TextureUse kPresenting{.sync = D3D12_BARRIER_SYNC_NONE,
                                 .access = D3D12_BARRIER_ACCESS_NO_ACCESS,
                                 .layout = D3D12_BARRIER_LAYOUT_PRESENT};
constexpr TextureUse kDrawing{.sync = D3D12_BARRIER_SYNC_RENDER_TARGET,
                              .access = D3D12_BARRIER_ACCESS_RENDER_TARGET,
                              .layout = D3D12_BARRIER_LAYOUT_RENDER_TARGET};
constexpr TextureUse kCopying{.sync = D3D12_BARRIER_SYNC_COPY,
                              .access = D3D12_BARRIER_ACCESS_COPY_SOURCE,
                              .layout = D3D12_BARRIER_LAYOUT_COPY_SOURCE};
// The tone map pass reads the high dynamic range target in its pixel shader, and the outline pass
// the selection mask.
constexpr TextureUse kToneMapping{.sync = D3D12_BARRIER_SYNC_PIXEL_SHADING,
                                  .access = D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                                  .layout = D3D12_BARRIER_LAYOUT_SHADER_RESOURCE};
// Between frames the high dynamic range target waits in the layout the next frame draws into it
// in, and no command uses it.
constexpr TextureUse kWaitingToDraw{.sync = D3D12_BARRIER_SYNC_NONE,
                                    .access = D3D12_BARRIER_ACCESS_NO_ACCESS,
                                    .layout = D3D12_BARRIER_LAYOUT_RENDER_TARGET};

// The shadow pass clears the shadow map and writes its depth.
constexpr TextureUse kDrawingShadows{.sync = D3D12_BARRIER_SYNC_DEPTH_STENCIL,
                                     .access = D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE,
                                     .layout = D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE};
// The mesh pipeline's pixel shader compares points with it.
constexpr TextureUse kSamplingShadows{.sync = D3D12_BARRIER_SYNC_PIXEL_SHADING,
                                      .access = D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                                      .layout = D3D12_BARRIER_LAYOUT_SHADER_RESOURCE};
// Between frames the shadow map waits in the layout the next frame draws into it in.
constexpr TextureUse kWaitingForShadows{.sync = D3D12_BARRIER_SYNC_NONE,
                                        .access = D3D12_BARRIER_ACCESS_NO_ACCESS,
                                        .layout = D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE};

void recordBarrier(ID3D12GraphicsCommandList7& list, ID3D12Resource& buffer, TextureUse before,
                   TextureUse after) {
    const D3D12_TEXTURE_BARRIER barrier{
        .SyncBefore = before.sync,
        .SyncAfter = after.sync,
        .AccessBefore = before.access,
        .AccessAfter = after.access,
        .LayoutBefore = before.layout,
        .LayoutAfter = after.layout,
        .pResource = &buffer,
        // 0xffffffff as the first mip level means every subresource.
        .Subresources = {.IndexOrFirstMipLevel = 0xffffffff,
                         .NumMipLevels = 0,
                         .FirstArraySlice = 0,
                         .NumArraySlices = 0,
                         .FirstPlane = 0,
                         .NumPlanes = 0},
        .Flags = D3D12_TEXTURE_BARRIER_FLAG_NONE,
    };
    const D3D12_BARRIER_GROUP group{
        .Type = D3D12_BARRIER_TYPE_TEXTURE,
        .NumBarriers = 1,
        .pTextureBarriers = &barrier,
    };
    list.Barrier(1, &group);
}

// A buffer in CPU-readable memory that one back buffer is copied into for a frame capture.
struct Readback {
    ComPtr<ID3D12Resource> buffer;
    // Where the back buffer's pixels are in the buffer. Each row starts at a multiple of 256
    // bytes, as copies from textures require, so rows may be followed by padding.
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rowCount = 0;
    UINT64 rowSize = 0;
    UINT64 size = 0;
};

std::expected<Readback, Error> createReadback(detail::RendererState& state) {
    // Every back buffer has the same description, so any one gives the footprint.
    const D3D12_RESOURCE_DESC backBufferDesc = state.backBuffers.front()->GetDesc();
    Readback readback;
    state.device->GetCopyableFootprints(&backBufferDesc, 0, 1, 0, &readback.footprint,
                                        &readback.rowCount, &readback.rowSize, &readback.size);

    const D3D12_HEAP_PROPERTIES heap{
        .Type = D3D12_HEAP_TYPE_READBACK,
        .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
        .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
        .CreationNodeMask = 0,
        .VisibleNodeMask = 0,
    };
    const D3D12_RESOURCE_DESC bufferDesc{
        .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
        .Alignment = 0,
        .Width = readback.size,
        .Height = 1,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = DXGI_FORMAT_UNKNOWN,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
        .Flags = D3D12_RESOURCE_FLAG_NONE,
    };
    // A buffer in a readback heap must be created ready to be copied into.
    if (const HRESULT result = state.device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &bufferDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
            IID_PPV_ARGS(&readback.buffer));
        FAILED(result)) {
        return std::unexpected(frameFailure(state, "CreateCommittedResource", result));
    }
    readback.buffer->SetName(L"frame capture readback");
    return readback;
}

// Copies the pixels out of the readback buffer, leaving the padding behind. The GPU must have
// finished the copy into it.
std::expected<FrameCapture, Error> readPixels(detail::RendererState& state,
                                              const Readback& readback) {
    const D3D12_RANGE readRange{.Begin = 0, .End = static_cast<SIZE_T>(readback.size)};
    void* mapped = nullptr;
    if (const HRESULT result = readback.buffer->Map(0, &readRange, &mapped); FAILED(result)) {
        return std::unexpected(frameFailure(state, "ID3D12Resource::Map", result));
    }
    const std::span source{static_cast<const std::uint8_t*>(mapped),
                           static_cast<std::size_t>(readback.size)};

    FrameCapture capture{.pixelSize = state.swapChainSize, .pixels = {}, .report = {}};
    const auto rowSize = static_cast<std::size_t>(readback.rowSize);
    capture.pixels.reserve(rowSize * readback.rowCount);
    for (UINT row = 0; row < readback.rowCount; ++row) {
        const auto rowStart =
            static_cast<std::size_t>(readback.footprint.Offset) +
            (static_cast<std::size_t>(row) * readback.footprint.Footprint.RowPitch);
        const auto rowBytes = source.subspan(rowStart, rowSize);
        capture.pixels.insert(capture.pixels.end(), rowBytes.begin(), rowBytes.end());
    }

    // An empty written range tells Direct3D the CPU wrote nothing.
    const D3D12_RANGE writtenRange{.Begin = 0, .End = 0};
    readback.buffer->Unmap(0, &writtenRange);
    return capture;
}

void recordCopy(ID3D12GraphicsCommandList7& list, ID3D12Resource& backBuffer,
                const Readback& readback) {
    const D3D12_TEXTURE_COPY_LOCATION destination{
        .pResource = readback.buffer.Get(),
        .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
        .PlacedFootprint = readback.footprint,
    };
    const D3D12_TEXTURE_COPY_LOCATION source{
        .pResource = &backBuffer,
        .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
        .SubresourceIndex = 0,
    };
    list.CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
}

// A buffer of the given size in a heap of the given type, such as GPU memory (DEFAULT) or memory
// the CPU writes and the GPU reads (UPLOAD).
std::expected<ComPtr<ID3D12Resource>, HRESULT> createBuffer(detail::RendererState& state,
                                                            D3D12_HEAP_TYPE heapType, UINT64 size,
                                                            D3D12_RESOURCE_STATES initialState) {
    const D3D12_HEAP_PROPERTIES heap{
        .Type = heapType,
        .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
        .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
        .CreationNodeMask = 0,
        .VisibleNodeMask = 0,
    };
    const D3D12_RESOURCE_DESC desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
        .Alignment = 0,
        .Width = size,
        .Height = 1,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = DXGI_FORMAT_UNKNOWN,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
        .Flags = D3D12_RESOURCE_FLAG_NONE,
    };
    ComPtr<ID3D12Resource> buffer;
    if (const HRESULT result = state.device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, initialState, nullptr, IID_PPV_ARGS(&buffer));
        FAILED(result)) {
        return std::unexpected(result);
    }
    return buffer;
}

// Readies the command list to record an upload's commands, and returns it.
std::expected<ID3D12GraphicsCommandList7*, Error> beginUpload(detail::RendererState& state) {
    // The previous upload was waited for, so the allocator is free. The command list may still
    // be executing a frame: a list can be reset as soon as it has been submitted.
    if (const HRESULT result = state.uploadAllocator->Reset(); FAILED(result)) {
        return std::unexpected(
            failure(state, "ID3D12CommandAllocator::Reset", result, Error::ResourceCreationFailed));
    }
    ID3D12GraphicsCommandList7* const list = state.commandList.Get();
    if (const HRESULT result = list->Reset(state.uploadAllocator.Get(), nullptr); FAILED(result)) {
        return std::unexpected(failure(state, "ID3D12GraphicsCommandList::Reset", result,
                                       Error::ResourceCreationFailed));
    }
    return list;
}

// Submits the upload's commands recorded since beginUpload(), and returns once the GPU has
// executed them. Every frame submitted before is finished too.
std::expected<void, Error> finishUpload(detail::RendererState& state) {
    if (const HRESULT result = state.commandList->Close(); FAILED(result)) {
        return std::unexpected(failure(state, "ID3D12GraphicsCommandList::Close", result,
                                       Error::ResourceCreationFailed));
    }
    const std::array<ID3D12CommandList*, 1> lists{state.commandList.Get()};
    state.queue->ExecuteCommandLists(static_cast<UINT>(lists.size()), lists.data());

    ++state.lastFenceValue;
    if (const HRESULT result = state.queue->Signal(state.fence.Get(), state.lastFenceValue);
        FAILED(result)) {
        return std::unexpected(
            failure(state, "ID3D12CommandQueue::Signal", result, Error::ResourceCreationFailed));
    }
    state.waitForFence(state.lastFenceValue);
    // On a removed device the wait returns at once, without the copy having been made.
    if (FAILED(state.device->GetDeviceRemovedReason())) {
        detail::logDeviceRemoval(*state.device.Get());
        return std::unexpected(Error::DeviceLost);
    }
    return {};
}

// Whether the given number of descriptors of the shader heap are free, after freeing what the GPU
// has finished with. Logs it if not.
bool hasFreeDescriptors(detail::RendererState& state, std::size_t count = 1) {
    state.freeFinishedResources();
    if (state.freeDescriptors.size() < count) {
        REAL_LOG_ERROR(Render,
                       "too few descriptors left: {} needed, {} free of the {} kept for meshes, "
                       "textures and environments",
                       count, state.freeDescriptors.size(), kResourceDescriptorCount);
        return false;
    }
    return true;
}

// Takes a free descriptor; hasFreeDescriptor() must have found one.
UINT takeDescriptor(detail::RendererState& state) {
    REAL_ASSERT(!state.freeDescriptors.empty());
    const UINT descriptor = state.freeDescriptors.back();
    state.freeDescriptors.pop_back();
    return descriptor;
}

// Creates a mesh's buffer in GPU memory, copies the vertices and then the indices into it through
// an upload buffer, and creates the view the vertex shader reads the vertices through.
std::expected<std::unique_ptr<detail::MeshState>, Error>
uploadMesh(detail::RendererState& state, std::span<const Vertex> vertices,
           std::span<const std::uint32_t> indices) {
    if (!hasFreeDescriptors(state)) {
        return std::unexpected(Error::ResourceCreationFailed);
    }

    const UINT64 vertexBytes = vertices.size_bytes();
    const UINT64 size = vertexBytes + indices.size_bytes();
    auto buffer = createBuffer(state, D3D12_HEAP_TYPE_DEFAULT, size, D3D12_RESOURCE_STATE_COMMON);
    if (!buffer) {
        return std::unexpected(failure(state, "CreateCommittedResource", buffer.error(),
                                       Error::ResourceCreationFailed));
    }
    // A buffer in an upload heap must be created readable by the GPU, and stays that way.
    auto upload =
        createBuffer(state, D3D12_HEAP_TYPE_UPLOAD, size, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!upload) {
        return std::unexpected(failure(state, "CreateCommittedResource", upload.error(),
                                       Error::ResourceCreationFailed));
    }
    (*buffer)->SetName(std::format(L"mesh {}", state.meshesCreated).c_str());
    (*upload)->SetName(std::format(L"mesh {} upload", state.meshesCreated).c_str());
    ++state.meshesCreated;

    // An empty read range tells Direct3D the CPU will not read the buffer, only write it.
    const D3D12_RANGE readRange{.Begin = 0, .End = 0};
    void* mapped = nullptr;
    if (const HRESULT result = (*upload)->Map(0, &readRange, &mapped); FAILED(result)) {
        return std::unexpected(
            failure(state, "ID3D12Resource::Map", result, Error::ResourceCreationFailed));
    }
    auto* const bytes = static_cast<std::byte*>(mapped);
    std::memcpy(bytes, vertices.data(), vertices.size_bytes());
    std::memcpy(bytes + vertexBytes, indices.data(), indices.size_bytes());
    // A null written range tells Direct3D the CPU may have written all of it.
    (*upload)->Unmap(0, nullptr);

    const auto list = beginUpload(state);
    if (!list) {
        return std::unexpected(list.error());
    }
    // A buffer created in the common state is promoted to a copy destination by the copy itself,
    // and returns to the common state once the GPU has finished the commands. From there, a frame
    // can read it as an index buffer and a shader resource without a barrier.
    (*list)->CopyResource(buffer->Get(), upload->Get());
    if (auto uploaded = finishUpload(state); !uploaded) {
        return std::unexpected(uploaded.error());
    }

    auto mesh = std::make_unique<detail::MeshState>();
    mesh->owner = &state;
    mesh->indexCount = static_cast<UINT>(indices.size());
    mesh->indexView = {.BufferLocation = (*buffer)->GetGPUVirtualAddress() + vertexBytes,
                       .SizeInBytes = static_cast<UINT>(indices.size_bytes()),
                       .Format = DXGI_FORMAT_R32_UINT};
    mesh->vertexDescriptor = takeDescriptor(state);
    glm::vec3 least = vertices.front().position;
    glm::vec3 greatest = least;
    for (const Vertex& vertex : vertices) {
        least = glm::min(least, vertex.position);
        greatest = glm::max(greatest, vertex.position);
    }
    mesh->boundsCentre = (least + greatest) * 0.5F;

    // A structured buffer view: the shader sees an array of Vertex.
    const D3D12_SHADER_RESOURCE_VIEW_DESC viewDesc{
        .Format = DXGI_FORMAT_UNKNOWN,
        .ViewDimension = D3D12_SRV_DIMENSION_BUFFER,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Buffer = {.FirstElement = 0,
                   .NumElements = static_cast<UINT>(vertices.size()),
                   .StructureByteStride = sizeof(Vertex),
                   .Flags = D3D12_BUFFER_SRV_FLAG_NONE},
    };
    state.device->CreateShaderResourceView(buffer->Get(), &viewDesc,
                                           shaderDescriptorAt(state, mesh->vertexDescriptor));
    mesh->buffer = std::move(*buffer);
    return mesh;
}

// Creates a texture, or an array of arraySize textures such as a cubemap's faces, in GPU memory
// with all of its mip levels, in the given layout: by default ready to be copied into.
std::expected<ComPtr<ID3D12Resource>, HRESULT>
createTextureResource(detail::RendererState& state, glm::ivec2 size, std::size_t mipLevels,
                      DXGI_FORMAT format,
                      D3D12_BARRIER_LAYOUT layout = D3D12_BARRIER_LAYOUT_COPY_DEST,
                      D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE, UINT16 arraySize = 1) {
    // Enhanced Barriers' creation call, which takes a layout rather than a legacy state
    // (docs/adr/0007-direct3d-12-on-windows.md).
    ComPtr<ID3D12Device10> device10;
    if (const HRESULT result = state.device.As(&device10); FAILED(result)) {
        return std::unexpected(result);
    }
    const D3D12_HEAP_PROPERTIES heap{
        .Type = D3D12_HEAP_TYPE_DEFAULT,
        .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
        .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
        .CreationNodeMask = 0,
        .VisibleNodeMask = 0,
    };
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Alignment = 0,
        .Width = static_cast<UINT64>(size.x),
        .Height = static_cast<UINT>(size.y),
        .DepthOrArraySize = arraySize,
        .MipLevels = static_cast<UINT16>(mipLevels),
        .Format = format,
        .SampleDesc = {.Count = 1, .Quality = 0},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
        .Flags = flags,
        .SamplerFeedbackMipRegion = {.Width = 0, .Height = 0, .Depth = 0},
    };
    ComPtr<ID3D12Resource> texture;
    if (const HRESULT result =
            device10->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc, layout, nullptr,
                                               nullptr, 0, nullptr, IID_PPV_ARGS(&texture));
        FAILED(result)) {
        return std::unexpected(result);
    }
    return texture;
}

// Records the change of a freshly copied texture's layout to the one the pixel shader samples it
// in, where it stays. Nothing later in the upload's commands reads it; the frames that do are
// submitted after the upload has finished.
void recordCopiedToShaderResource(ID3D12GraphicsCommandList7& list, ID3D12Resource& texture) {
    const D3D12_TEXTURE_BARRIER barrier{
        .SyncBefore = D3D12_BARRIER_SYNC_COPY,
        .SyncAfter = D3D12_BARRIER_SYNC_NONE,
        .AccessBefore = D3D12_BARRIER_ACCESS_COPY_DEST,
        .AccessAfter = D3D12_BARRIER_ACCESS_NO_ACCESS,
        .LayoutBefore = D3D12_BARRIER_LAYOUT_COPY_DEST,
        .LayoutAfter = D3D12_BARRIER_LAYOUT_SHADER_RESOURCE,
        .pResource = &texture,
        // 0xffffffff as the first mip level means every subresource.
        .Subresources = {.IndexOrFirstMipLevel = 0xffffffff,
                         .NumMipLevels = 0,
                         .FirstArraySlice = 0,
                         .NumArraySlices = 0,
                         .FirstPlane = 0,
                         .NumPlanes = 0},
        .Flags = D3D12_TEXTURE_BARRIER_FLAG_NONE,
    };
    const D3D12_BARRIER_GROUP group{
        .Type = D3D12_BARRIER_TYPE_TEXTURE,
        .NumBarriers = 1,
        .pTextureBarriers = &barrier,
    };
    list.Barrier(1, &group);
}

// Creates a texture in GPU memory, copies each mip level into it through an upload buffer, and
// creates the view the pixel shader samples it through. The description has been checked.
std::expected<std::unique_ptr<detail::TextureState>, Error>
uploadTexture(detail::RendererState& state, const TextureDesc& desc) {
    if (!hasFreeDescriptors(state)) {
        return std::unexpected(Error::ResourceCreationFailed);
    }

    const auto mipLevels = static_cast<UINT>(desc.mips.size());
    const DXGI_FORMAT format = textureFormat(desc.encoding);
    auto texture = createTextureResource(state, desc.size, mipLevels, format);
    if (!texture) {
        return std::unexpected(failure(state, "CreateCommittedResource3", texture.error(),
                                       Error::ResourceCreationFailed));
    }
    // Copies from a buffer into a texture need each level at a 512-byte boundary and each row at
    // a 256-byte one, so the upload buffer holds the levels as Direct3D lays them out.
    const D3D12_RESOURCE_DESC textureDesc = (*texture)->GetDesc();
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(mipLevels);
    std::vector<UINT> rowCounts(mipLevels);
    std::vector<UINT64> rowSizes(mipLevels);
    UINT64 uploadSize = 0;
    state.device->GetCopyableFootprints(&textureDesc, 0, mipLevels, 0, footprints.data(),
                                        rowCounts.data(), rowSizes.data(), &uploadSize);

    // A buffer in an upload heap must be created readable by the GPU, and stays that way.
    auto upload =
        createBuffer(state, D3D12_HEAP_TYPE_UPLOAD, uploadSize, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!upload) {
        return std::unexpected(failure(state, "CreateCommittedResource", upload.error(),
                                       Error::ResourceCreationFailed));
    }
    (*texture)->SetName(std::format(L"texture {}", state.texturesCreated).c_str());
    (*upload)->SetName(std::format(L"texture {} upload", state.texturesCreated).c_str());
    ++state.texturesCreated;

    // An empty read range tells Direct3D the CPU will not read the buffer, only write it.
    const D3D12_RANGE readRange{.Begin = 0, .End = 0};
    void* mapped = nullptr;
    if (const HRESULT result = (*upload)->Map(0, &readRange, &mapped); FAILED(result)) {
        return std::unexpected(
            failure(state, "ID3D12Resource::Map", result, Error::ResourceCreationFailed));
    }
    const std::span destination{static_cast<std::byte*>(mapped),
                                static_cast<std::size_t>(uploadSize)};
    for (const auto& [source, footprint, rowCount, rowBytesInUpload] :
         std::views::zip(desc.mips, footprints, rowCounts, rowSizes)) {
        const auto rowSize = static_cast<std::size_t>(rowBytesInUpload);
        for (UINT row = 0; row < rowCount; ++row) {
            const std::size_t rowStart =
                static_cast<std::size_t>(footprint.Offset) +
                (static_cast<std::size_t>(row) * footprint.Footprint.RowPitch);
            const auto rowBytes = source.subspan(static_cast<std::size_t>(row) * rowSize, rowSize);
            std::ranges::copy(rowBytes, destination.subspan(rowStart, rowSize).begin());
        }
    }
    // A null written range tells Direct3D the CPU may have written all of it.
    (*upload)->Unmap(0, nullptr);

    const auto list = beginUpload(state);
    if (!list) {
        return std::unexpected(list.error());
    }
    for (UINT level = 0; level < mipLevels; ++level) {
        const D3D12_TEXTURE_COPY_LOCATION target{
            .pResource = texture->Get(),
            .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
            .SubresourceIndex = level,
        };
        const D3D12_TEXTURE_COPY_LOCATION source{
            .pResource = upload->Get(),
            .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
            .PlacedFootprint = footprints.at(level),
        };
        (*list)->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
    }
    recordCopiedToShaderResource(**list, *texture->Get());
    if (auto uploaded = finishUpload(state); !uploaded) {
        return std::unexpected(uploaded.error());
    }

    auto created = std::make_unique<detail::TextureState>();
    created->owner = &state;
    created->descriptor = takeDescriptor(state);
    created->encoding = desc.encoding;
    const D3D12_SHADER_RESOURCE_VIEW_DESC viewDesc{
        .Format = format,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {.MostDetailedMip = 0,
                      .MipLevels = mipLevels,
                      .PlaneSlice = 0,
                      .ResourceMinLODClamp = 0.0F},
    };
    state.device->CreateShaderResourceView(texture->Get(), &viewDesc,
                                           shaderDescriptorAt(state, created->descriptor));
    created->texture = std::move(*texture);
    return created;
}

// A 1x1 texture of one texel, which the renderer samples in place of a material's missing
// texture. Fails with PipelineCreationFailed, as it is part of what drawing needs.
std::expected<std::unique_ptr<detail::TextureState>, Error>
createDefaultTexture(detail::RendererState& state, std::array<std::byte, 4> texel,
                     ColorEncoding encoding, const wchar_t* name) {
    const std::array<std::span<const std::byte>, 1> mips{texel};
    auto texture = uploadTexture(state, {.size = {1, 1}, .mips = mips, .encoding = encoding});
    if (!texture) {
        REAL_LOG_ERROR(Render, "could not create a default texture: {}", toString(texture.error()));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    (*texture)->texture->SetName(name);
    return texture;
}

// The textures a material without a texture samples in its place.
std::expected<void, Error> createDefaultTextures(detail::RendererState& state) {
    constexpr std::byte kFull{0xff};
    // 128 rather than 127.5, which a byte cannot hold: the normal leans from the mesh's own by
    // about a third of a degree, too little to see.
    constexpr std::byte kHalf{0x80};
    auto white = createDefaultTexture(state, {kFull, kFull, kFull, kFull}, ColorEncoding::Srgb,
                                      L"white texture");
    if (!white) {
        return std::unexpected(white.error());
    }
    auto flatNormal = createDefaultTexture(state, {kHalf, kHalf, kFull, kFull},
                                           ColorEncoding::Linear, L"flat normal texture");
    if (!flatNormal) {
        return std::unexpected(flatNormal.error());
    }
    state.whiteTexture = std::move(*white);
    state.flatNormalTexture = std::move(*flatNormal);
    return {};
}

// A compute shader writes the texture, or reads it, through an unordered-access view.
constexpr TextureUse kComputeWriting{.sync = D3D12_BARRIER_SYNC_COMPUTE_SHADING,
                                     .access = D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
                                     .layout = D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS};
// A compute shader samples the texture.
constexpr TextureUse kComputeReading{.sync = D3D12_BARRIER_SYNC_COMPUTE_SHADING,
                                     .access = D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                                     .layout = D3D12_BARRIER_LAYOUT_SHADER_RESOURCE};
// A copy has just written the texture.
constexpr TextureUse kCopiedInto{.sync = D3D12_BARRIER_SYNC_COPY,
                                 .access = D3D12_BARRIER_ACCESS_COPY_DEST,
                                 .layout = D3D12_BARRIER_LAYOUT_COPY_DEST};
// Once computed, the BRDF lookup table and an environment's cubemaps wait in the layout shaders
// sample them in. The frames that do are submitted after the GPU has finished computing them.
constexpr TextureUse kWaitingToBeSampled{.sync = D3D12_BARRIER_SYNC_NONE,
                                         .access = D3D12_BARRIER_ACCESS_NO_ACCESS,
                                         .layout = D3D12_BARRIER_LAYOUT_SHADER_RESOURCE};

// The root constants of the BRDF lookup table's compute shader, which it reads as its own
// BrdfLookupTableConstants (src/render/shaders/brdf_lookup_table.hlsl).
struct BrdfLookupTableConstants {
    std::uint32_t tableIndex = 0;
};
static_assert(std::is_trivially_copyable_v<BrdfLookupTableConstants>);
static_assert(sizeof(BrdfLookupTableConstants) / sizeof(std::uint32_t) <=
              detail::kComputeConstantCount);

// Computes the BRDF lookup table on the GPU and returns once it has finished, leaving the table and
// the view the mesh pipeline samples it through in the state. The compute pipeline and the
// unordered-access view it writes through are needed only here, and let go afterwards. Fails with
// PipelineCreationFailed, as it is part of what drawing needs.
std::expected<void, Error> createBrdfLookupTable(detail::RendererState& state) {
    auto rootSignature = detail::createComputeRootSignature(*state.device.Get());
    if (!rootSignature) {
        return std::unexpected(rootSignature.error());
    }
    auto pipeline = detail::createComputePipeline(*state.device.Get(), *rootSignature->Get(),
                                                  detail::ComputeShader::BrdfLookupTable);
    if (!pipeline) {
        return std::unexpected(pipeline.error());
    }
    auto table = createTextureResource(
        state, {detail::kBrdfLookupTableSize, detail::kBrdfLookupTableSize}, 1,
        kBrdfLookupTableFormat, kComputeWriting.layout, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    if (!table) {
        REAL_LOG_ERROR(Render, "could not create the BRDF lookup table: {}",
                       describe(table.error()));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    (*table)->SetName(L"BRDF lookup table");

    // The heap was created moments ago, so it has descriptors to spare.
    const UINT writeDescriptor = takeDescriptor(state);
    const D3D12_UNORDERED_ACCESS_VIEW_DESC writeView{
        .Format = kBrdfLookupTableFormat,
        .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MipSlice = 0, .PlaneSlice = 0},
    };
    state.device->CreateUnorderedAccessView(table->Get(), nullptr, &writeView,
                                            shaderDescriptorAt(state, writeDescriptor));

    const auto list = beginUpload(state);
    if (!list) {
        return std::unexpected(Error::PipelineCreationFailed);
    }
    // The heap must be set before a root signature that indexes it directly.
    const std::array<ID3D12DescriptorHeap*, 1> heaps{state.shaderHeap.Get()};
    (*list)->SetDescriptorHeaps(static_cast<UINT>(heaps.size()), heaps.data());
    (*list)->SetComputeRootSignature(rootSignature->Get());
    (*list)->SetPipelineState(pipeline->Get());
    const BrdfLookupTableConstants constants{.tableIndex = writeDescriptor};
    (*list)->SetComputeRoot32BitConstants(detail::kComputeConstantsParameter,
                                          sizeof(constants) / sizeof(std::uint32_t), &constants, 0);
    constexpr UINT kGroupCount = kBrdfLookupTableSide / detail::kComputeGroupSize;
    (*list)->Dispatch(kGroupCount, kGroupCount, 1);
    recordBarrier(**list, *table->Get(), kComputeWriting, kWaitingToBeSampled);
    if (auto computed = finishUpload(state); !computed) {
        return std::unexpected(Error::PipelineCreationFailed);
    }
    // The GPU has finished with the unordered-access view.
    state.freeDescriptors.push_back(writeDescriptor);

    state.brdfLookupTableDescriptor = takeDescriptor(state);
    const D3D12_SHADER_RESOURCE_VIEW_DESC readView{
        .Format = kBrdfLookupTableFormat,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {.MostDetailedMip = 0,
                      .MipLevels = 1,
                      .PlaneSlice = 0,
                      .ResourceMinLODClamp = 0.0F},
    };
    state.device->CreateShaderResourceView(
        table->Get(), &readView, shaderDescriptorAt(state, state.brdfLookupTableDescriptor));
    state.brdfLookupTable = std::move(*table);
    return {};
}

// The root constants of the environment's compute shaders, which they read as their own
// EnvironmentConstants (src/render/shaders/environment.hlsl).
struct EnvironmentConstants {
    std::uint32_t sourceIndex = 0;
    std::uint32_t destinationIndex = 0;
    float roughness = 0.0F;
};
static_assert(std::is_trivially_copyable_v<EnvironmentConstants>);
static_assert(offsetof(EnvironmentConstants, destinationIndex) == sizeof(std::uint32_t));
static_assert(offsetof(EnvironmentConstants, roughness) == 2 * sizeof(std::uint32_t));
static_assert(sizeof(EnvironmentConstants) / sizeof(std::uint32_t) <=
              detail::kComputeConstantCount);

// The specular cubemap's most detailed level, for roughness 0, is a copy of the source's level of
// the same size.
constexpr auto kSpecularSourceLevel = static_cast<UINT>(std::countr_zero(
    static_cast<unsigned int>(detail::kEnvironmentSourceSize / detail::kEnvironmentSpecularSize)));
static_assert((detail::kEnvironmentSourceSize >> kSpecularSourceLevel) ==
                  detail::kEnvironmentSpecularSize,
              "the specular cubemap must be as large as one of the source's levels");
// How many views of an environment's cubemaps it keeps, one for each, in EnvironmentCube's order.
constexpr std::size_t kEnvironmentCubeCount = 3;
static_assert(static_cast<std::size_t>(detail::EnvironmentCube::Irradiance) + 1 ==
              kEnvironmentCubeCount);

// Descriptors borrowed for views that are needed only while the GPU makes something. They are
// handed back when this goes out of scope: once the GPU has finished with them, or without its
// having used them.
class ScratchDescriptors {
  public:
    explicit ScratchDescriptors(detail::RendererState& state) noexcept : m_state(&state) {}
    ScratchDescriptors(const ScratchDescriptors&) = delete;
    ScratchDescriptors& operator=(const ScratchDescriptors&) = delete;
    ScratchDescriptors(ScratchDescriptors&&) = delete;
    ScratchDescriptors& operator=(ScratchDescriptors&&) = delete;
    ~ScratchDescriptors() {
        // The free list held every one of them before, so it has room for them again.
        m_state->freeDescriptors.insert(m_state->freeDescriptors.end(), m_taken.begin(),
                                        m_taken.end());
    }

    // Takes a free descriptor; hasFreeDescriptors() must have found enough.
    UINT take() {
        m_taken.push_back(takeDescriptor(*m_state));
        return m_taken.back();
    }

  private:
    detail::RendererState* m_state;
    std::vector<UINT> m_taken;
};

// What making an environment needs besides its cubemaps, created for each one and let go once it
// is made: the environment is made rarely, and these would otherwise be kept for nothing.
struct EnvironmentPasses {
    ComPtr<ID3D12RootSignature> rootSignature;
    ComPtr<ID3D12PipelineState> panoramaToCube;
    ComPtr<ID3D12PipelineState> downsample;
    ComPtr<ID3D12PipelineState> copy;
    ComPtr<ID3D12PipelineState> specular;
    ComPtr<ID3D12PipelineState> irradiance;
};

std::expected<EnvironmentPasses, Error> createEnvironmentPasses(ID3D12Device& device) {
    auto rootSignature = detail::createComputeRootSignature(device);
    if (!rootSignature) {
        return std::unexpected(rootSignature.error());
    }
    EnvironmentPasses passes;
    passes.rootSignature = std::move(*rootSignature);
    const std::array pipelines{
        std::pair{std::addressof(passes.panoramaToCube), detail::ComputeShader::PanoramaToCube},
        std::pair{std::addressof(passes.downsample), detail::ComputeShader::DownsampleCube},
        std::pair{std::addressof(passes.copy), detail::ComputeShader::CopyCube},
        std::pair{std::addressof(passes.specular), detail::ComputeShader::PrefilterSpecular},
        std::pair{std::addressof(passes.irradiance), detail::ComputeShader::ConvolveIrradiance},
    };
    for (const auto& [pipeline, shader] : pipelines) {
        auto created = detail::createComputePipeline(device, *passes.rootSignature.Get(), shader);
        if (!created) {
            return std::unexpected(created.error());
        }
        *pipeline = std::move(*created);
    }
    return passes;
}

// The panorama's texture, and the upload buffer filled with its pixels to copy into it.
struct StagedPanorama {
    ComPtr<ID3D12Resource> texture;
    ComPtr<ID3D12Resource> upload;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
};

// Creates the panorama's texture, and fills an upload buffer with its pixels as Direct3D lays the
// texture out, each multiplied by scale. A pixel whose brightest channel would then be more than
// the environment's 16-bit floats hold is dimmed until it fits, keeping its hue, and how many were
// is logged.
std::expected<StagedPanorama, Error> stagePanorama(detail::RendererState& state, glm::ivec2 size,
                                                   std::span<const float> pixels, float scale) {
    auto texture = createTextureResource(state, size, 1, kPanoramaFormat);
    if (!texture) {
        return std::unexpected(failure(state, "CreateCommittedResource3", texture.error(),
                                       Error::ResourceCreationFailed));
    }
    const D3D12_RESOURCE_DESC textureDesc = (*texture)->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rowCount = 0;
    UINT64 rowSize = 0;
    UINT64 uploadSize = 0;
    state.device->GetCopyableFootprints(&textureDesc, 0, 1, 0, &footprint, &rowCount, &rowSize,
                                        &uploadSize);
    // A buffer in an upload heap must be created readable by the GPU, and stays that way.
    auto upload =
        createBuffer(state, D3D12_HEAP_TYPE_UPLOAD, uploadSize, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!upload) {
        return std::unexpected(failure(state, "CreateCommittedResource", upload.error(),
                                       Error::ResourceCreationFailed));
    }

    // An empty read range tells Direct3D the CPU will not read the buffer, only write it.
    const D3D12_RANGE readRange{.Begin = 0, .End = 0};
    void* mapped = nullptr;
    if (const HRESULT result = (*upload)->Map(0, &readRange, &mapped); FAILED(result)) {
        return std::unexpected(
            failure(state, "ID3D12Resource::Map", result, Error::ResourceCreationFailed));
    }
    const std::span destination{static_cast<std::byte*>(mapped),
                                static_cast<std::size_t>(uploadSize)};
    const auto width = static_cast<std::size_t>(size.x);
    std::size_t dimmed = 0;
    for (std::size_t row = 0; row < rowCount; ++row) {
        const std::size_t rowStart =
            static_cast<std::size_t>(footprint.Offset) + (row * footprint.Footprint.RowPitch);
        for (std::size_t column = 0; column < width; ++column) {
            const std::size_t pixel = (row * width) + column;
            glm::vec3 color = glm::make_vec3(pixels.subspan(pixel * 3, 3).data()) * scale;
            if (const float brightest = std::max({color.x, color.y, color.z});
                brightest > kLargestHalf) {
                color *= kLargestHalf / brightest;
                ++dimmed;
            }
            const glm::vec4 texel{color, 1.0F};
            std::memcpy(
                destination.subspan(rowStart + (column * sizeof(texel)), sizeof(texel)).data(),
                &texel, sizeof(texel));
        }
    }
    // A null written range tells Direct3D the CPU may have written all of it.
    (*upload)->Unmap(0, nullptr);
    if (dimmed > 0) {
        REAL_LOG_WARN(Render,
                      "{} of the panorama's pixels were brighter than an environment holds and "
                      "were dimmed to {} nits; a lower luminance ceiling or illuminance keeps them",
                      dimmed, kLargestHalf);
    }
    return StagedPanorama{
        .texture = std::move(*texture), .upload = std::move(*upload), .footprint = footprint};
}

// Two timestamp queries around the commands that make an environment, and the buffer they are
// resolved into, to log the GPU time it took.
struct CreationTimer {
    ComPtr<ID3D12QueryHeap> queries;
    ComPtr<ID3D12Resource> readback;
};

constexpr UINT kCreationTimestampCount = 2;

std::expected<CreationTimer, Error> createCreationTimer(detail::RendererState& state) {
    CreationTimer timer;
    const D3D12_QUERY_HEAP_DESC heapDesc{
        .Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP,
        .Count = kCreationTimestampCount,
        .NodeMask = 0,
    };
    if (const HRESULT result =
            state.device->CreateQueryHeap(&heapDesc, IID_PPV_ARGS(&timer.queries));
        FAILED(result)) {
        return std::unexpected(
            failure(state, "CreateQueryHeap", result, Error::ResourceCreationFailed));
    }
    // A buffer in a readback heap must be created ready to be copied into.
    auto readback =
        createBuffer(state, D3D12_HEAP_TYPE_READBACK, sizeof(UINT64) * kCreationTimestampCount,
                     D3D12_RESOURCE_STATE_COPY_DEST);
    if (!readback) {
        return std::unexpected(failure(state, "CreateCommittedResource", readback.error(),
                                       Error::ResourceCreationFailed));
    }
    timer.readback = std::move(*readback);
    return timer;
}

// The time between the two timestamps, once the GPU has resolved them; empty if they are
// meaningless, as after device loss.
std::optional<std::chrono::duration<double, std::milli>> elapsed(const detail::RendererState& state,
                                                                 const CreationTimer& timer) {
    const D3D12_RANGE readRange{.Begin = 0, .End = sizeof(UINT64) * kCreationTimestampCount};
    void* mapped = nullptr;
    if (FAILED(timer.readback->Map(0, &readRange, &mapped))) {
        return std::nullopt;
    }
    std::array<UINT64, kCreationTimestampCount> ticks{};
    std::memcpy(ticks.data(), mapped, sizeof(ticks));
    // An empty written range tells Direct3D the CPU wrote nothing.
    const D3D12_RANGE writtenRange{.Begin = 0, .End = 0};
    timer.readback->Unmap(0, &writtenRange);
    if (ticks.at(1) < ticks.at(0) || state.timestampFrequency == 0) {
        return std::nullopt;
    }
    return std::chrono::duration<double>(static_cast<double>(ticks.at(1) - ticks.at(0)) /
                                         static_cast<double>(state.timestampFrequency));
}

// Writes an unordered-access view of one mip level of all six faces of a cubemap, which the
// environment's shaders read and write as an array of six textures.
void createCubeLevelView(detail::RendererState& state, ID3D12Resource& cube, UINT mipLevel,
                         UINT descriptor) {
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view{
        .Format = kEnvironmentFormat,
        .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY,
        .Texture2DArray = {.MipSlice = mipLevel,
                           .FirstArraySlice = 0,
                           .ArraySize = kCubeFaceCount,
                           .PlaneSlice = 0},
    };
    state.device->CreateUnorderedAccessView(&cube, nullptr, &view,
                                            shaderDescriptorAt(state, descriptor));
}

// Writes the view shaders sample a whole cubemap through, with a direction, every level of it.
void createCubeView(detail::RendererState& state, ID3D12Resource& cube, UINT descriptor) {
    const D3D12_SHADER_RESOURCE_VIEW_DESC view{
        .Format = kEnvironmentFormat,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .TextureCube = {.MostDetailedMip = 0,
                        .MipLevels = cube.GetDesc().MipLevels,
                        .ResourceMinLODClamp = 0.0F},
    };
    state.device->CreateShaderResourceView(&cube, &view, shaderDescriptorAt(state, descriptor));
}

// Records one pass of the environment's compute shaders over every face of a level of the given
// size: one thread per texel, in square groups that may reach beyond the level's edge.
void recordPass(ID3D12GraphicsCommandList7& list, ID3D12PipelineState& pipeline,
                const EnvironmentConstants& constants, int size) {
    list.SetPipelineState(&pipeline);
    list.SetComputeRoot32BitConstants(detail::kComputeConstantsParameter,
                                      sizeof(constants) / sizeof(std::uint32_t), &constants, 0);
    const UINT groups =
        (static_cast<UINT>(size) + detail::kComputeGroupSize - 1) / detail::kComputeGroupSize;
    list.Dispatch(groups, groups, kCubeFaceCount);
}

// Makes an environment's cubemaps from the panorama, its pixels multiplied by scale, and returns
// once the GPU has finished, with the views shaders sample them through.
std::expected<std::unique_ptr<detail::EnvironmentState>, Error>
buildEnvironment(detail::RendererState& state, glm::ivec2 size, std::span<const float> pixels,
                 float scale) {
    constexpr int kSourceSize = detail::kEnvironmentSourceSize;
    constexpr int kSpecularSize = detail::kEnvironmentSpecularSize;
    constexpr auto kSpecularLevels = static_cast<UINT>(detail::kEnvironmentSpecularMipCount);
    const auto sourceLevels = static_cast<UINT>(mipCount({kSourceSize, kSourceSize}));
    // While it is made: a view of the panorama, of each level the passes write, and of the whole
    // source; afterwards, one of each cubemap.
    const std::size_t descriptorCount =
        1 + sourceLevels + kSpecularLevels + 1 + 1 + kEnvironmentCubeCount;
    if (!hasFreeDescriptors(state, descriptorCount)) {
        return std::unexpected(Error::ResourceCreationFailed);
    }

    auto passes = createEnvironmentPasses(*state.device.Get());
    if (!passes) {
        return std::unexpected(passes.error());
    }
    auto panorama = stagePanorama(state, size, pixels, scale);
    if (!panorama) {
        return std::unexpected(panorama.error());
    }
    auto timer = createCreationTimer(state);
    if (!timer) {
        return std::unexpected(timer.error());
    }

    auto environment = std::make_unique<detail::EnvironmentState>();
    environment->owner = &state;
    // Each cubemap is created where the passes write it.
    const std::array<std::tuple<int, UINT, const wchar_t*>, kEnvironmentCubeCount> cubes{{
        {kSourceSize, sourceLevels, L"source"},
        {kSpecularSize, kSpecularLevels, L"specular"},
        {detail::kEnvironmentIrradianceSize, 1, L"irradiance"},
    }};
    for (auto&& [held, cube] : std::views::zip(environment->cubes, cubes)) {
        const auto& [side, levels, name] = cube;
        auto resource = createTextureResource(
            state, {side, side}, levels, kEnvironmentFormat, kComputeWriting.layout,
            D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, static_cast<UINT16>(kCubeFaceCount));
        if (!resource) {
            return std::unexpected(failure(state, "CreateCommittedResource3", resource.error(),
                                           Error::ResourceCreationFailed));
        }
        (*resource)->SetName(
            std::format(L"environment {} {}", state.environmentsCreated, name).c_str());
        held.resource = std::move(*resource);
    }
    panorama->texture->SetName(
        std::format(L"environment {} panorama", state.environmentsCreated).c_str());
    ++state.environmentsCreated;
    ID3D12Resource& source =
        *environment->cubes.at(static_cast<std::size_t>(detail::EnvironmentCube::Source))
             .resource.Get();
    ID3D12Resource& specular =
        *environment->cubes.at(static_cast<std::size_t>(detail::EnvironmentCube::Specular))
             .resource.Get();
    ID3D12Resource& irradiance =
        *environment->cubes.at(static_cast<std::size_t>(detail::EnvironmentCube::Irradiance))
             .resource.Get();

    ScratchDescriptors scratch{state};
    const UINT panoramaView = scratch.take();
    const D3D12_SHADER_RESOURCE_VIEW_DESC panoramaViewDesc{
        .Format = kPanoramaFormat,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {.MostDetailedMip = 0,
                      .MipLevels = 1,
                      .PlaneSlice = 0,
                      .ResourceMinLODClamp = 0.0F},
    };
    state.device->CreateShaderResourceView(panorama->texture.Get(), &panoramaViewDesc,
                                           shaderDescriptorAt(state, panoramaView));
    std::vector<UINT> sourceLevelViews;
    for (UINT level = 0; level < sourceLevels; ++level) {
        sourceLevelViews.push_back(scratch.take());
        createCubeLevelView(state, source, level, sourceLevelViews.back());
    }
    std::vector<UINT> specularLevelViews;
    for (UINT level = 0; level < kSpecularLevels; ++level) {
        specularLevelViews.push_back(scratch.take());
        createCubeLevelView(state, specular, level, specularLevelViews.back());
    }
    const UINT irradianceLevelView = scratch.take();
    createCubeLevelView(state, irradiance, 0, irradianceLevelView);
    const UINT sourceView = scratch.take();
    createCubeView(state, source, sourceView);

    const auto commands = beginUpload(state);
    if (!commands) {
        return std::unexpected(commands.error());
    }
    ID3D12GraphicsCommandList7& list = **commands;
    // The heap must be set before a root signature that indexes it directly.
    const std::array<ID3D12DescriptorHeap*, 1> heaps{state.shaderHeap.Get()};
    list.SetDescriptorHeaps(static_cast<UINT>(heaps.size()), heaps.data());
    list.SetComputeRootSignature(passes->rootSignature.Get());
    list.EndQuery(timer->queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);

    const D3D12_TEXTURE_COPY_LOCATION panoramaTarget{
        .pResource = panorama->texture.Get(),
        .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
        .SubresourceIndex = 0,
    };
    const D3D12_TEXTURE_COPY_LOCATION panoramaSource{
        .pResource = panorama->upload.Get(),
        .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
        .PlacedFootprint = panorama->footprint,
    };
    list.CopyTextureRegion(&panoramaTarget, 0, 0, 0, &panoramaSource, nullptr);
    recordBarrier(list, *panorama->texture.Get(), kCopiedInto, kComputeReading);

    recordPass(list, *passes->panoramaToCube.Get(),
               {.sourceIndex = panoramaView, .destinationIndex = sourceLevelViews.front()},
               kSourceSize);
    // Each level is averaged from the one before, which must be written first.
    for (UINT level = 1; level < sourceLevels; ++level) {
        recordBarrier(list, source, kComputeWriting, kComputeWriting);
        recordPass(list, *passes->downsample.Get(),
                   {.sourceIndex = sourceLevelViews.at(level - 1),
                    .destinationIndex = sourceLevelViews.at(level)},
                   std::max(kSourceSize >> level, 1));
    }
    recordBarrier(list, source, kComputeWriting, kComputeWriting);
    recordPass(list, *passes->copy.Get(),
               {.sourceIndex = sourceLevelViews.at(kSpecularSourceLevel),
                .destinationIndex = specularLevelViews.front()},
               kSpecularSize);
    recordBarrier(list, source, kComputeWriting, kComputeReading);
    for (UINT level = 1; level < kSpecularLevels; ++level) {
        const float roughness = static_cast<float>(level) / static_cast<float>(kSpecularLevels - 1);
        recordPass(list, *passes->specular.Get(),
                   {.sourceIndex = sourceView,
                    .destinationIndex = specularLevelViews.at(level),
                    .roughness = roughness},
                   kSpecularSize >> level);
    }
    recordPass(list, *passes->irradiance.Get(),
               {.sourceIndex = sourceView, .destinationIndex = irradianceLevelView},
               detail::kEnvironmentIrradianceSize);
    recordBarrier(list, source, kComputeReading, kWaitingToBeSampled);
    recordBarrier(list, specular, kComputeWriting, kWaitingToBeSampled);
    recordBarrier(list, irradiance, kComputeWriting, kWaitingToBeSampled);

    list.EndQuery(timer->queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
    list.ResolveQueryData(timer->queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0,
                          kCreationTimestampCount, timer->readback.Get(), 0);
    if (auto made = finishUpload(state); !made) {
        return std::unexpected(made.error());
    }
    if (const auto time = elapsed(state, *timer)) {
        REAL_LOG_INFO(Render,
                      "made an environment from a {} x {} panorama in {:.1f} ms of GPU time",
                      size.x, size.y, time->count());
    }

    for (detail::HeldResource& held : environment->cubes) {
        held.descriptor = takeDescriptor(state);
        createCubeView(state, *held.resource.Get(), held.descriptor);
    }
    return environment;
}

// Copies subresources of a texture that waits to be sampled back to the CPU, and returns each
// one's rows one after another, without the padding copies need between them. Returns once the GPU
// has finished every frame submitted before.
std::expected<std::vector<std::byte>, Error> readSubresources(detail::RendererState& state,
                                                              ID3D12Resource& texture,
                                                              std::span<const UINT> subresources) {
    const D3D12_RESOURCE_DESC textureDesc = texture.GetDesc();
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(subresources.size());
    std::vector<UINT> rowCounts(subresources.size());
    std::vector<UINT64> rowSizes(subresources.size());
    UINT64 size = 0;
    for (auto&& [subresource, footprint, rowCount, rowSize] :
         std::views::zip(subresources, footprints, rowCounts, rowSizes)) {
        // Each subresource starts at a multiple of 512 bytes, as copies into buffers need.
        size = (size + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1) /
               D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
        UINT64 subresourceSize = 0;
        state.device->GetCopyableFootprints(&textureDesc, subresource, 1, size, &footprint,
                                            &rowCount, &rowSize, &subresourceSize);
        size += subresourceSize;
    }
    // A buffer in a readback heap must be created ready to be copied into.
    auto readback =
        createBuffer(state, D3D12_HEAP_TYPE_READBACK, size, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!readback) {
        return std::unexpected(failure(state, "CreateCommittedResource", readback.error(),
                                       Error::ResourceCreationFailed));
    }
    (*readback)->SetName(L"texture readback");

    const auto list = beginUpload(state);
    if (!list) {
        return std::unexpected(list.error());
    }
    recordBarrier(**list, texture, kWaitingToBeSampled, kCopying);
    for (const auto& [subresource, footprint] : std::views::zip(subresources, footprints)) {
        const D3D12_TEXTURE_COPY_LOCATION destination{
            .pResource = readback->Get(),
            .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
            .PlacedFootprint = footprint,
        };
        const D3D12_TEXTURE_COPY_LOCATION source{
            .pResource = &texture,
            .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
            .SubresourceIndex = subresource,
        };
        (*list)->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    }
    recordBarrier(**list, texture, kCopying, kWaitingToBeSampled);
    if (auto copied = finishUpload(state); !copied) {
        return std::unexpected(copied.error());
    }

    const D3D12_RANGE readRange{.Begin = 0, .End = static_cast<SIZE_T>(size)};
    void* mapped = nullptr;
    if (const HRESULT result = (*readback)->Map(0, &readRange, &mapped); FAILED(result)) {
        return std::unexpected(
            failure(state, "ID3D12Resource::Map", result, Error::ResourceCreationFailed));
    }
    const std::span bytes{static_cast<const std::byte*>(mapped), static_cast<std::size_t>(size)};
    std::vector<std::byte> texels;
    for (const auto& [footprint, rowCount, rowSize] :
         std::views::zip(footprints, rowCounts, rowSizes)) {
        for (UINT row = 0; row < rowCount; ++row) {
            const std::size_t rowStart =
                static_cast<std::size_t>(footprint.Offset) +
                (static_cast<std::size_t>(row) * footprint.Footprint.RowPitch);
            const auto rowBytes = bytes.subspan(rowStart, static_cast<std::size_t>(rowSize));
            texels.insert(texels.end(), rowBytes.begin(), rowBytes.end());
        }
    }
    // An empty written range tells Direct3D the CPU wrote nothing.
    const D3D12_RANGE writtenRange{.Begin = 0, .End = 0};
    (*readback)->Unmap(0, &writtenRange);
    return texels;
}

// The back buffer's width divided by its height, which the camera's view is fitted to, so that
// nothing is stretched.
float aspectRatio(const detail::RendererState& state) {
    return static_cast<float>(state.swapChainSize.x) / static_cast<float>(state.swapChainSize.y);
}

// Creates the buffer each frame slot's constants are written into, and maps it for as long as it
// exists. Fails with PipelineCreationFailed, as it is part of what drawing needs.
std::expected<void, Error> createFrameConstants(detail::RendererState& state) {
    // A buffer in an upload heap must be created readable by the GPU, and stays that way.
    auto buffer =
        createBuffer(state, D3D12_HEAP_TYPE_UPLOAD, kFrameConstantsStride * kFramesInFlight,
                     D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!buffer) {
        REAL_LOG_ERROR(Render, "could not create the frame constants: {}",
                       describe(buffer.error()));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    (*buffer)->SetName(L"frame constants");
    // An empty read range tells Direct3D the CPU will not read the buffer, only write it. An
    // upload heap's buffer may stay mapped while the GPU reads it.
    const D3D12_RANGE readRange{.Begin = 0, .End = 0};
    void* mapped = nullptr;
    if (const HRESULT result = (*buffer)->Map(0, &readRange, &mapped); FAILED(result)) {
        REAL_LOG_ERROR(Render, "could not map the frame constants: {}", describe(result));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    state.frameConstantsMemory = {
        static_cast<std::byte*>(mapped),
        static_cast<std::size_t>(kFrameConstantsStride * kFramesInFlight)};
    state.frameConstants = std::move(*buffer);
    return {};
}

// Creates the buffer each frame slot copies its picked pixel into. Fails with
// PipelineCreationFailed, as it is part of what drawing needs.
std::expected<void, Error> createPickReadback(detail::RendererState& state) {
    // A buffer in a readback heap must be created ready to be copied into, and stays that way.
    auto buffer =
        createBuffer(state, D3D12_HEAP_TYPE_READBACK, kPickReadbackStride * kFramesInFlight,
                     D3D12_RESOURCE_STATE_COPY_DEST);
    if (!buffer) {
        REAL_LOG_ERROR(Render, "could not create the pick readback: {}", describe(buffer.error()));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    (*buffer)->SetName(L"pick readback");
    state.pickReadback = std::move(*buffer);
    return {};
}

// The frame's environment, checked to be one this renderer made; nothing if it has none.
const detail::EnvironmentState* frameEnvironment(const detail::RendererState& state,
                                                 const FrameDesc& frame) {
    if (frame.environment == nullptr) {
        return nullptr;
    }
    const detail::EnvironmentState& environment = detail::environmentState(*frame.environment);
    REAL_ASSERT(environment.owner == &state,
                "a frame's environment must be made by the renderer that draws it");
    return &environment;
}

// What the pixel shader needs to know about the frame, the shadow map's place included if the
// frame draws one, and the environment's cubemaps if it has one.
FrameConstants frameConstants(const detail::RendererState& state, const FrameDesc& frame,
                              bool drawsShadows) {
    REAL_ASSERT(glm::dot(frame.light.direction, frame.light.direction) > 0.0F,
                "the light's direction must not be zero");
    REAL_ASSERT(frame.light.illuminance >= 0.0F, "the light's illuminance must not be negative");
    REAL_ASSERT(glm::all(glm::greaterThanEqual(frame.ambient.sky, glm::vec3{0.0F})) &&
                    glm::all(glm::greaterThanEqual(frame.ambient.ground, glm::vec3{0.0F})),
                "the ambient light's luminances must not be negative");
    REAL_ASSERT(std::isfinite(frame.shadows.distance) &&
                    frame.shadows.distance > frame.camera.nearPlane,
                "the shadow distance must be finite and beyond the camera's near plane");
    REAL_ASSERT(std::isfinite(frame.shadows.normalOffset) && frame.shadows.normalOffset >= 0.0F &&
                    std::isfinite(frame.shadows.filterRadius) && frame.shadows.filterRadius >= 0.0F,
                "the shadows' normal offset and filter radius must be finite and not negative");
    REAL_ASSERT(frame.shadows.splitBlend >= 0.0F && frame.shadows.splitBlend <= 1.0F,
                "the shadows' split blend must be from 0 to 1");
    FrameConstants constants{
        .towardsLight = -glm::normalize(frame.light.direction),
        .exposure = exposureMultiplier(frame.camera),
        .lightIlluminance = glm::vec4{frame.light.color * frame.light.illuminance, 0.0F},
        .skyLuminance = glm::vec4{frame.ambient.sky, 0.0F},
        .groundLuminance = glm::vec4{frame.ambient.ground, 0.0F},
        .cameraPosition = frame.camera.position,
        .tintCascades = frame.shadows.tintCascades ? 1U : 0U,
        .cameraForward = frame.camera.orientation * glm::vec3{0.0F, 0.0F, -1.0F},
        .shadowsEnabled = drawsShadows ? 1U : 0U,
        .shadowMapIndex = state.shadowMapDescriptor,
        .brdfLookupTableIndex = state.brdfLookupTableDescriptor};
    if (drawsShadows) {
        const auto slices =
            cascadeSlices(frame.camera.nearPlane, frame.shadows.distance, frame.shadows.splitBlend);
        for (std::size_t cascade = 0; cascade < kCascadeCount; ++cascade) {
            const ViewSlice slice = slices.at(cascade);
            constants.shadowClipFromWorld.at(cascade) =
                shadowClipFromWorld(frame.camera, aspectRatio(state), frame.light.direction, slice,
                                    state.shadowMapSize);
            const auto component = static_cast<glm::length_t>(cascade);
            constants.cascadeEnds[component] = slice.farDistance;
            constants.cascadeNormalOffsets[component] =
                frame.shadows.normalOffset *
                shadowTexelSize(frame.camera, aspectRatio(state), slice, state.shadowMapSize);
        }
        // Texture coordinates run from 0 to 1 across each layer.
        constants.shadowFilterSpacing =
            frame.shadows.filterRadius / static_cast<float>(state.shadowMapSize);
    }
    if (const detail::EnvironmentState* environment = frameEnvironment(state, frame)) {
        REAL_ASSERT(std::isfinite(frame.environmentYaw), "the environment's yaw must be finite");
        const auto cube = [environment](detail::EnvironmentCube which) {
            return environment->cubes.at(static_cast<std::size_t>(which)).descriptor;
        };
        constants.environmentLights = 1;
        constants.environmentSpecularIndex = cube(detail::EnvironmentCube::Specular);
        constants.environmentIrradianceIndex = cube(detail::EnvironmentCube::Irradiance);
        constants.environmentYaw = {std::cos(frame.environmentYaw), std::sin(frame.environmentYaw)};
    }
    return constants;
}

// Writes the frame's constants into the frame slot's part of the buffer, which the GPU must have
// finished reading, and returns where the GPU finds them.
D3D12_GPU_VIRTUAL_ADDRESS writeFrameConstants(detail::RendererState& state, UINT slotIndex,
                                              const FrameConstants& constants) {
    const std::size_t offset = static_cast<std::size_t>(kFrameConstantsStride) * slotIndex;
    std::memcpy(state.frameConstantsMemory.subspan(offset, sizeof(constants)).data(), &constants,
                sizeof(constants));
    return state.frameConstants->GetGPUVirtualAddress() + offset;
}

// Records setting the shader heap, the root signature and the frame's constants, which every pass
// that draws the scene uses.
void recordRootSetup(detail::RendererState& state, D3D12_GPU_VIRTUAL_ADDRESS frameConstants) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    // The heap must be set before a root signature that indexes it directly.
    std::array<ID3D12DescriptorHeap*, 1> heaps{state.shaderHeap.Get()};
    list.SetDescriptorHeaps(static_cast<UINT>(heaps.size()), heaps.data());
    list.SetGraphicsRootSignature(state.rootSignature.Get());
    list.SetGraphicsRootConstantBufferView(detail::kFrameConstantsParameter, frameConstants);
}

// Records a viewport that maps clip space to a whole target of the given size, and a scissor that
// lets every pixel of it through.
void recordViewport(ID3D12GraphicsCommandList7& list, glm::ivec2 size) {
    const D3D12_VIEWPORT viewport{
        .TopLeftX = 0.0F,
        .TopLeftY = 0.0F,
        .Width = static_cast<float>(size.x),
        .Height = static_cast<float>(size.y),
        .MinDepth = 0.0F,
        .MaxDepth = 1.0F,
    };
    const D3D12_RECT scissor{.left = 0, .top = 0, .right = size.x, .bottom = size.y};
    list.RSSetViewports(1, &viewport);
    list.RSSetScissorRects(1, &scissor);
}

// Where the view of the texture a material samples in one of its slots is in the descriptor heap.
// The texture must hold the given encoding; if the slot is empty, the fallback is sampled instead.
UINT materialTexture(const detail::RendererState& state, const Texture* texture,
                     ColorEncoding encoding, const detail::TextureState& fallback) {
    if (texture == nullptr) {
        return fallback.descriptor;
    }
    const detail::TextureState& textureState = detail::textureState(*texture);
    REAL_ASSERT(textureState.owner == &state,
                "a material's texture must be made by the renderer that draws it");
    REAL_ASSERT(textureState.encoding == encoding,
                "a material's texture must hold what its slot expects: sRGB colour for the base "
                "colour and emission, linear numbers for metallic, roughness, occlusion and "
                "normals");
    return textureState.descriptor;
}

// The same for one of the slots that multiply a value, whose fallback is the white texture. White
// is 1 in both encodings, so it stands in for either.
UINT multiplyingTexture(const detail::RendererState& state, const Texture* texture,
                        ColorEncoding encoding) {
    return materialTexture(state, texture, encoding, *state.whiteTexture);
}

// The mesh a drawable draws, checked to be one this renderer made; nothing if it has none.
const detail::MeshState* drawnMesh(const detail::RendererState& state, const Drawable& drawable) {
    if (drawable.mesh == nullptr) {
        return nullptr;
    }
    const detail::MeshState& mesh = detail::meshState(*drawable.mesh);
    REAL_ASSERT(mesh.owner == &state,
                "a drawable's mesh must be made by the renderer that draws it");
    return &mesh;
}

// Recreates the shadow pipelines if the frame's depth bias differs from the one they were created
// with, which is part of their pipeline state; a frame with the same bias keeps them. Frames
// already submitted may still draw with the old pipelines, so this first waits for the GPU to
// finish them: a stall only on a frame whose bias changes, such as while a slider is dragged.
std::expected<void, Error> updateShadowPipeline(detail::RendererState& state,
                                                const Shadows& shadows) {
    if (shadows.constantDepthBias == state.shadowConstantDepthBias &&
        shadows.slopeScaledDepthBias == state.shadowSlopeScaledDepthBias) {
        return {};
    }
    REAL_ASSERT(std::isfinite(shadows.slopeScaledDepthBias),
                "the shadows' slope-scaled depth bias must be finite");
    auto pipelines = createShadowPipelines(state, shadows);
    if (!pipelines) {
        return std::unexpected(pipelines.error());
    }
    state.waitForFence(state.lastFenceValue);
    state.shadowPipelines = std::move(*pipelines);
    state.shadowConstantDepthBias = shadows.constantDepthBias;
    state.shadowSlopeScaledDepthBias = shadows.slopeScaledDepthBias;
    return {};
}

// Records, for each cascade, clearing its layer of the shadow map and drawing every drawable's mesh
// into it from the light, then moving the whole array to the layout the mesh pipeline samples it
// in. recordRootSetup() must have been recorded; this sets its own viewport.
void recordShadowMaps(detail::RendererState& state, const FrameDesc& frame,
                      const std::array<glm::mat4, kCascadeCount>& shadowClipFromWorld) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    // Every frame leaves the shadow map in the depth-write layout, and nothing earlier in this list
    // has used it, so it needs no barrier here.
    recordViewport(list, glm::ivec2{state.shadowMapSize});
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    for (std::size_t cascade = 0; cascade < kCascadeCount; ++cascade) {
        const D3D12_CPU_DESCRIPTOR_HANDLE depth =
            dsvAt(state, kFirstCascadeViewIndex + static_cast<UINT>(cascade));
        list.ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, kDepthClearValue, 0, 0, nullptr);
        list.OMSetRenderTargets(0, nullptr, FALSE, &depth);
        // Every drawable but the transparent ones, which cast no shadows, none left out for lying
        // outside the cascade, which clips it away; each culled and cut out as it is in the scene,
        // so that a double-sided one casts a shadow whichever side faces the light, and a cut-out
        // one in its cut shape.
        for (const Drawable& drawable : frame.drawables) {
            const detail::MeshState* const mesh = drawnMesh(state, drawable);
            if (mesh == nullptr || drawable.material.alphaMode == AlphaMode::Transparent) {
                continue;
            }
            const Material& material = drawable.material;
            list.SetPipelineState(pipelineFor(state.shadowPipelines, material));
            // The shadow vertex shader reads the first two, and only the cut-out pixel shader the
            // coverage's.
            const DrawConstants constants{
                .clipFromLocal = shadowClipFromWorld.at(cascade) * drawable.transform,
                .baseColor = material.baseColor,
                .vertexBufferIndex = mesh->vertexDescriptor,
                .baseColorTextureIndex =
                    multiplyingTexture(state, material.baseColorTexture, ColorEncoding::Srgb),
                .alphaCutoff = material.alphaCutoff};
            list.SetGraphicsRoot32BitConstants(detail::kDrawConstantsParameter,
                                               detail::kDrawConstantCount, &constants, 0);
            list.IASetIndexBuffer(&mesh->indexView);
            list.DrawIndexedInstanced(mesh->indexCount, 1, 0, 0, 0);
        }
    }
    recordBarrier(list, *state.shadowMap.Get(), kDrawingShadows, kSamplingShadows);
}

// Records drawing one drawable's mesh with the pipeline that has been set, passing it the
// drawable's transform and material in the draw constants.
void recordDrawable(detail::RendererState& state, const Drawable& drawable,
                    const detail::MeshState& mesh, const glm::mat4& clipFromWorld) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    const Material& material = drawable.material;
    REAL_ASSERT(material.metallic >= 0.0F && material.metallic <= 1.0F &&
                    material.roughness >= 0.0F && material.roughness <= 1.0F,
                "a material's metallic and roughness must each be from 0 to 1");
    REAL_ASSERT(material.occlusionStrength >= 0.0F && material.occlusionStrength <= 1.0F,
                "a material's occlusion strength must be from 0 to 1");
    REAL_ASSERT(material.alphaCutoff >= 0.0F && material.alphaCutoff <= 1.0F,
                "a material's alpha cutoff must be from 0 to 1");
    REAL_ASSERT(glm::all(glm::greaterThanEqual(material.emissive, glm::vec3{0.0F})),
                "a material's emissive luminance must not be negative");
    REAL_ASSERT(std::isfinite(material.normalScale), "a material's normal scale must be finite");
    const UINT baseColorTexture =
        multiplyingTexture(state, material.baseColorTexture, ColorEncoding::Srgb);
    const UINT metallicRoughnessTexture =
        multiplyingTexture(state, material.metallicRoughnessTexture, ColorEncoding::Linear);
    const UINT emissiveTexture =
        multiplyingTexture(state, material.emissiveTexture, ColorEncoding::Srgb);
    const UINT occlusionTexture =
        multiplyingTexture(state, material.occlusionTexture, ColorEncoding::Linear);
    const UINT normalTexture = materialTexture(state, material.normalTexture, ColorEncoding::Linear,
                                               *state.flatNormalTexture);
    const DrawConstants constants{.clipFromLocal = clipFromWorld * drawable.transform,
                                  .worldFromLocal = glm::mat3x4{glm::transpose(drawable.transform)},
                                  .baseColor = material.baseColor,
                                  .vertexBufferIndex = mesh.vertexDescriptor,
                                  .baseColorTextureIndex = baseColorTexture,
                                  .metallic = material.metallic,
                                  .roughness = material.roughness,
                                  .metallicRoughnessTextureIndex = metallicRoughnessTexture,
                                  .emissiveTextureIndex = emissiveTexture,
                                  .occlusionTextureIndex = occlusionTexture,
                                  .occlusionStrength = material.occlusionStrength,
                                  .emissive = material.emissive,
                                  .normalScale = material.normalScale,
                                  .normalTextureIndex = normalTexture,
                                  .alphaCutoff = material.alphaCutoff};
    list.SetGraphicsRoot32BitConstants(detail::kDrawConstantsParameter, detail::kDrawConstantCount,
                                       &constants, 0);
    list.IASetIndexBuffer(&mesh.indexView);
    // Each index picks a vertex, and SV_VertexID is the index itself.
    list.DrawIndexedInstanced(mesh.indexCount, 1, 0, 0, 0);
}

// The matrix from world space to the camera's clip space for the frame.
glm::mat4 clipFromWorldFor(const detail::RendererState& state, const FrameDesc& frame) {
    return clipFromView(frame.camera, aspectRatio(state)) * viewFromWorld(frame.camera);
}

// Records setting the high dynamic range target and the depth buffer as the ones drawn into.
void recordSceneTargets(detail::RendererState& state) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    const D3D12_CPU_DESCRIPTOR_HANDLE renderTarget = rtvAt(state, kHdrTargetViewIndex);
    const D3D12_CPU_DESCRIPTOR_HANDLE depth = dsvAt(state, kDepthBufferViewIndex);
    list.OMSetRenderTargets(1, &renderTarget, FALSE, &depth);
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

// Records drawing the frame's opaque and cut-out drawables into the high dynamic range target, with
// the depth buffer. recordRootSetup() and a viewport covering the whole target must have been
// recorded.
void recordOpaqueDrawables(detail::RendererState& state, const FrameDesc& frame) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    recordSceneTargets(state);
    const glm::mat4 clipFromWorld = clipFromWorldFor(state, frame);
    for (const Drawable& drawable : frame.drawables) {
        const detail::MeshState* const mesh = drawnMesh(state, drawable);
        if (mesh == nullptr || drawable.material.alphaMode == AlphaMode::Transparent) {
            continue;
        }
        list.SetPipelineState(pipelineFor(state.meshPipelines, drawable.material));
        recordDrawable(state, drawable, *mesh, clipFromWorld);
    }
}

// Records blending the frame's transparent drawables over the high dynamic range target, farthest
// first by how far the centre of their mesh's bounds, moved by their transform, lies in front of
// the camera along its line of sight; drawables equally far keep the order they were given in. A
// double-sided one is drawn twice, its back faces and then its front faces. Nothing is recorded if
// there are none. recordRootSetup() and a viewport covering the whole target must have been
// recorded (docs/adr/0030-cut-out-and-transparent-materials.md).
void recordTransparentDrawables(detail::RendererState& state, const FrameDesc& frame) {
    std::vector<detail::SortedTransparent>& sorted = state.sortedTransparents;
    sorted.clear();
    const glm::vec3 forward = frame.camera.orientation * glm::vec3{0.0F, 0.0F, -1.0F};
    for (const Drawable& drawable : frame.drawables) {
        const detail::MeshState* const mesh = drawnMesh(state, drawable);
        if (mesh == nullptr || drawable.material.alphaMode != AlphaMode::Transparent) {
            continue;
        }
        const glm::vec3 centre =
            glm::vec3{drawable.transform * glm::vec4{mesh->boundsCentre, 1.0F}};
        sorted.push_back({.drawable = &drawable,
                          .mesh = mesh,
                          .depth = glm::dot(centre - frame.camera.position, forward)});
    }
    if (sorted.empty()) {
        return;
    }
    std::ranges::stable_sort(sorted, std::ranges::greater{}, &detail::SortedTransparent::depth);

    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    recordSceneTargets(state);
    const glm::mat4 clipFromWorld = clipFromWorldFor(state, frame);
    ID3D12PipelineState* const front =
        state.transparentPipelines.at(static_cast<std::size_t>(detail::Face::Front)).Get();
    ID3D12PipelineState* const back =
        state.transparentPipelines.at(static_cast<std::size_t>(detail::Face::Back)).Get();
    for (const detail::SortedTransparent& transparent : sorted) {
        if (transparent.drawable->material.doubleSided) {
            list.SetPipelineState(back);
            recordDrawable(state, *transparent.drawable, *transparent.mesh, clipFromWorld);
        }
        list.SetPipelineState(front);
        recordDrawable(state, *transparent.drawable, *transparent.mesh, clipFromWorld);
    }
}

// Whether the pixel lies within a target of the given size.
bool isInside(glm::ivec2 pixel, glm::ivec2 size) {
    return pixel.x >= 0 && pixel.y >= 0 && pixel.x < size.x && pixel.y < size.y;
}

// Records picking the pixel (docs/adr/0031-editing-scenes.md): clearing the ID target and the depth
// buffer, which the scene no longer needs, drawing every drawable's object ID into them, nearest
// winning, and copying the pixel into the slot's part of the pick readback buffer. The pixel must
// lie within the ID target. recordRootSetup() and a viewport covering the whole target must have
// been recorded.
void recordPick(detail::RendererState& state, const FrameDesc& frame, UINT slotIndex,
                glm::ivec2 pixel) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    // Every frame leaves the ID target in the render-target layout, and nothing earlier in this
    // list has used it, so it needs no barrier here.
    const D3D12_CPU_DESCRIPTOR_HANDLE idTarget = rtvAt(state, kIdTargetViewIndex);
    const D3D12_CPU_DESCRIPTOR_HANDLE depth = dsvAt(state, kDepthBufferViewIndex);
    list.ClearRenderTargetView(idTarget, kIdTargetClearColor.data(), 0, nullptr);
    list.ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, kDepthClearValue, 0, 0, nullptr);
    list.OMSetRenderTargets(1, &idTarget, FALSE, &depth);
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const glm::mat4 clipFromWorld = clipFromWorldFor(state, frame);
    for (const Drawable& drawable : frame.drawables) {
        const detail::MeshState* const mesh = drawnMesh(state, drawable);
        if (mesh == nullptr) {
            continue;
        }
        const Material& material = drawable.material;
        // A transparent drawable is picked as if it were opaque, wherever it is drawn at all.
        const detail::Coverage coverage = material.alphaMode == AlphaMode::Cutout
                                              ? detail::Coverage::CutOut
                                              : detail::Coverage::Ignored;
        const detail::Culling culling =
            material.doubleSided ? detail::Culling::None : detail::Culling::BackFaces;
        list.SetPipelineState(pipelineAt(state.pickPipelines, coverage, culling).Get());
        // The vertex shader reads the first two, the cut-out pixel shader the coverage's, and
        // every pixel shader the object ID.
        const DrawConstants constants{.clipFromLocal = clipFromWorld * drawable.transform,
                                      .baseColor = material.baseColor,
                                      .vertexBufferIndex = mesh->vertexDescriptor,
                                      .baseColorTextureIndex = multiplyingTexture(
                                          state, material.baseColorTexture, ColorEncoding::Srgb),
                                      .alphaCutoff = material.alphaCutoff,
                                      .objectId = drawable.objectId};
        list.SetGraphicsRoot32BitConstants(detail::kDrawConstantsParameter,
                                           detail::kDrawConstantCount, &constants, 0);
        list.IASetIndexBuffer(&mesh->indexView);
        list.DrawIndexedInstanced(mesh->indexCount, 1, 0, 0, 0);
    }

    ID3D12Resource& target = *state.idTarget.Get();
    recordBarrier(list, target, kDrawing, kCopying);
    const D3D12_TEXTURE_COPY_LOCATION destination{
        .pResource = state.pickReadback.Get(),
        .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
        .PlacedFootprint = {.Offset = kPickReadbackStride * slotIndex,
                            .Footprint = {.Format = kIdTargetFormat,
                                          .Width = 1,
                                          .Height = 1,
                                          .Depth = 1,
                                          .RowPitch = kPickReadbackRowPitch}},
    };
    const D3D12_TEXTURE_COPY_LOCATION source{
        .pResource = &target,
        .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
        .SubresourceIndex = 0,
    };
    const auto x = static_cast<UINT>(pixel.x);
    const auto y = static_cast<UINT>(pixel.y);
    const D3D12_BOX box{
        .left = x, .top = y, .front = 0, .right = x + 1, .bottom = y + 1, .back = 1};
    list.CopyTextureRegion(&destination, 0, 0, 0, &source, &box);
    recordBarrier(list, target, kCopying, kWaitingToDraw);
}

// Whether the frame has a selected drawable to outline.
bool hasSelection(const FrameDesc& frame) {
    return std::ranges::any_of(frame.drawables, [](const Drawable& drawable) {
        return drawable.selected && drawable.mesh != nullptr;
    });
}

// Records clearing the selection mask and drawing every selected drawable into it, without a depth
// test, so that the mask holds their whole silhouette (docs/adr/0031-editing-scenes.md).
// recordRootSetup() and a viewport covering the whole mask must have been recorded.
void recordSelectionMask(detail::RendererState& state, const FrameDesc& frame) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    // Every frame leaves the mask in the render-target layout, and nothing earlier in this list has
    // used it, so it needs no barrier here.
    const D3D12_CPU_DESCRIPTOR_HANDLE mask = rtvAt(state, kSelectionMaskViewIndex);
    list.ClearRenderTargetView(mask, kSelectionMaskClearColor.data(), 0, nullptr);
    list.OMSetRenderTargets(1, &mask, FALSE, nullptr);
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const glm::mat4 clipFromWorld = clipFromWorldFor(state, frame);
    for (const Drawable& drawable : frame.drawables) {
        const detail::MeshState* const mesh = drawnMesh(state, drawable);
        if (!drawable.selected || mesh == nullptr) {
            continue;
        }
        const Material& material = drawable.material;
        // A transparent drawable is outlined as if it were opaque, as it is picked.
        const detail::Coverage coverage = material.alphaMode == AlphaMode::Cutout
                                              ? detail::Coverage::CutOut
                                              : detail::Coverage::Ignored;
        const detail::Culling culling =
            material.doubleSided ? detail::Culling::None : detail::Culling::BackFaces;
        list.SetPipelineState(pipelineAt(state.selectionMaskPipelines, coverage, culling).Get());
        // The vertex shader reads the first two, the cut-out pixel shader the coverage's.
        const DrawConstants constants{.clipFromLocal = clipFromWorld * drawable.transform,
                                      .baseColor = material.baseColor,
                                      .vertexBufferIndex = mesh->vertexDescriptor,
                                      .baseColorTextureIndex = multiplyingTexture(
                                          state, material.baseColorTexture, ColorEncoding::Srgb),
                                      .alphaCutoff = material.alphaCutoff};
        list.SetGraphicsRoot32BitConstants(detail::kDrawConstantsParameter,
                                           detail::kDrawConstantCount, &constants, 0);
        list.IASetIndexBuffer(&mesh->indexView);
        list.DrawIndexedInstanced(mesh->indexCount, 1, 0, 0, 0);
    }
}

// Records drawing the selection outline from the selection mask into the render target the view
// points to, which covers the whole back buffer. The mask must be in the shader-resource layout,
// and recordRootSetup() and a viewport covering the whole target must have been recorded.
void recordOutline(detail::RendererState& state, D3D12_CPU_DESCRIPTOR_HANDLE renderTarget) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    list.SetPipelineState(state.outlinePipeline.Get());
    list.OMSetRenderTargets(1, &renderTarget, FALSE, nullptr);
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const OutlineConstants constants{.color = kSelectionOutlineColor,
                                     .maskIndex = state.selectionMaskDescriptor,
                                     .width = kSelectionOutlineWidth};
    list.SetGraphicsRoot32BitConstants(detail::kDrawConstantsParameter,
                                       detail::kOutlineConstantCount, &constants, 0);
    list.DrawInstanced(3, 1, 0, 0);
}

// The environment the frame shows behind the scene, if it has one and shows it.
const detail::EnvironmentState* shownEnvironment(const detail::RendererState& state,
                                                 const FrameDesc& frame) {
    return frame.showEnvironment ? frameEnvironment(state, frame) : nullptr;
}

// Maps a point in the camera's clip space to the direction the environment is sampled in for it:
// back to view space, turned into world space by the camera's orientation alone, so that the
// environment stays put wherever the camera moves, and then turned back by the environment's yaw,
// since an environment turned by the yaw shows in a direction what it showed without yaw in that
// direction turned back.
glm::mat4 environmentFromClip(const Camera& camera, float aspectRatio, float yaw) {
    REAL_ASSERT(std::isfinite(yaw), "the environment's yaw must be finite");
    const glm::mat4 unturned = glm::rotate(glm::mat4{1.0F}, -yaw, glm::vec3{0.0F, 1.0F, 0.0F});
    return unturned * glm::mat4_cast(camera.orientation) *
           glm::inverse(clipFromView(camera, aspectRatio));
}

// Records drawing the environment into the high dynamic range target wherever no drawable covers
// it. recordRootSetup() and a viewport covering the whole target must have been recorded.
void recordBackground(detail::RendererState& state, const FrameDesc& frame,
                      const detail::EnvironmentState& environment) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    list.SetPipelineState(state.backgroundPipeline.Get());
    const D3D12_CPU_DESCRIPTOR_HANDLE renderTarget = rtvAt(state, kHdrTargetViewIndex);
    const D3D12_CPU_DESCRIPTOR_HANDLE depth = dsvAt(state, kDepthBufferViewIndex);
    list.OMSetRenderTargets(1, &renderTarget, FALSE, &depth);
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const BackgroundConstants constants{
        .environmentFromClip =
            environmentFromClip(frame.camera, aspectRatio(state), frame.environmentYaw),
        .exposure = exposureMultiplier(frame.camera),
        .environmentIndex =
            environment.cubes.at(static_cast<std::size_t>(detail::EnvironmentCube::Source))
                .descriptor};
    list.SetGraphicsRoot32BitConstants(detail::kDrawConstantsParameter,
                                       detail::kBackgroundConstantCount, &constants, 0);
    // One triangle, whose corners the vertex shader makes from SV_VertexID.
    list.DrawInstanced(3, 1, 0, 0);
}

// Records tone mapping the high dynamic range target into the render target the view points to,
// which covers the whole back buffer. The target must be in the shader-resource layout, and
// recordRootSetup() and a viewport covering the whole target must have been recorded.
void recordToneMap(detail::RendererState& state, const FrameDesc& frame,
                   D3D12_CPU_DESCRIPTOR_HANDLE renderTarget) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    list.SetPipelineState(state.toneMapPipeline.Get());
    list.OMSetRenderTargets(1, &renderTarget, FALSE, nullptr);
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const ToneMapConstants constants{.clearColor = frame.clearColor,
                                     .hdrTargetIndex = state.hdrTargetDescriptor,
                                     .toneMapper = static_cast<std::uint32_t>(frame.toneMapper)};
    list.SetGraphicsRoot32BitConstants(detail::kDrawConstantsParameter,
                                       detail::kToneMapConstantCount, &constants, 0);
    // One triangle, whose corners the vertex shader makes from SV_VertexID.
    list.DrawInstanced(3, 1, 0, 0);
}

// Records drawing the tool UI into the render target the view points to.
void recordToolUi(detail::RendererState& state, ImDrawData& ui,
                  D3D12_CPU_DESCRIPTOR_HANDLE renderTarget) {
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    // ImGui's backend sets its own root signature, pipeline, viewport and scissor, but reads its
    // textures through the heap the list has set.
    std::array<ID3D12DescriptorHeap*, 1> heaps{state.shaderHeap.Get()};
    list.SetDescriptorHeaps(static_cast<UINT>(heaps.size()), heaps.data());
    list.OMSetRenderTargets(1, &renderTarget, FALSE, nullptr);
    state.toolUi->record(list, ui);
}

// Records writing the frame's constants, drawing the cascades' shadow maps if the frame has
// shadows, clearing the high dynamic range target and the depth buffer, drawing the frame's opaque
// and cut-out drawables into them, the environment behind them if it is shown, and the transparent
// drawables over both, picking the frame's pixel if it has one, tone mapping the result into the
// current back buffer over the clear colour, outlining the selected drawables if there are any,
// drawing the tool UI over it and, if a readback is given, copying the back buffer there.
std::expected<void, Error> recordFrame(detail::RendererState& state, detail::FrameSlot& slot,
                                       UINT slotIndex, const FrameDesc& frame,
                                       const Readback* readback) {
    // Without drawables there is nothing to cast a shadow or to receive one.
    const bool drawsShadows = frame.shadows.enabled && !frame.drawables.empty();
    if (drawsShadows) {
        if (auto updated = updateShadowPipeline(state, frame.shadows); !updated) {
            return std::unexpected(updated.error());
        }
    }
    if (const HRESULT result = slot.allocator->Reset(); FAILED(result)) {
        return std::unexpected(frameFailure(state, "ID3D12CommandAllocator::Reset", result));
    }
    ID3D12GraphicsCommandList7& list = *state.commandList.Get();
    if (const HRESULT result = list.Reset(slot.allocator.Get(), nullptr); FAILED(result)) {
        return std::unexpected(frameFailure(state, "ID3D12GraphicsCommandList::Reset", result));
    }
    const UINT firstTimestamp = slotIndex * kTimestampsPerFrame;
    list.EndQuery(state.timestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, firstTimestamp);

    const UINT backBufferIndex = state.swapChain->GetCurrentBackBufferIndex();
    ID3D12Resource& backBuffer = *state.backBuffers.at(backBufferIndex).Get();
    const D3D12_CPU_DESCRIPTOR_HANDLE view = rtvAt(state, backBufferIndex);

    // The high dynamic range target is already in the render-target layout, as every frame leaves
    // it, and nothing earlier in this list has used it, so it needs no barrier here.
    ID3D12Resource& hdrTarget = *state.hdrTarget.Get();
    list.ClearRenderTargetView(rtvAt(state, kHdrTargetViewIndex), kHdrTargetClearColor.data(), 0,
                               nullptr);
    list.ClearDepthStencilView(dsvAt(state, kDepthBufferViewIndex), D3D12_CLEAR_FLAG_DEPTH,
                               kDepthClearValue, 0, 0, nullptr);

    const FrameConstants constants = frameConstants(state, frame, drawsShadows);
    recordRootSetup(state, writeFrameConstants(state, slotIndex, constants));
    if (drawsShadows) {
        recordShadowMaps(state, frame, constants.shadowClipFromWorld);
    }
    recordViewport(list, state.swapChainSize);
    if (!frame.drawables.empty()) {
        recordOpaqueDrawables(state, frame);
    }
    // After the opaque drawables, so that only the pixels they leave uncovered are shaded, and
    // before the transparent ones, which blend over it.
    if (const detail::EnvironmentState* environment = shownEnvironment(state, frame)) {
        recordBackground(state, frame, *environment);
    }
    if (!frame.drawables.empty()) {
        recordTransparentDrawables(state, frame);
    }
    slot.hasPick = frame.pick.has_value();
    slot.pickCopied = slot.hasPick && isInside(*frame.pick, state.swapChainSize);
    if (slot.pickCopied) {
        recordPick(state, frame, slotIndex, *frame.pick);
    }
    const bool outlines = hasSelection(frame);
    if (outlines) {
        recordSelectionMask(state, frame);
    }
    if (drawsShadows) {
        recordBarrier(list, *state.shadowMap.Get(), kSamplingShadows, kWaitingForShadows);
    }

    recordBarrier(list, hdrTarget, kDrawing, kToneMapping);
    recordBarrier(list, backBuffer, kPresenting, kDrawing);
    recordToneMap(state, frame, view);
    recordBarrier(list, hdrTarget, kToneMapping, kWaitingToDraw);
    if (outlines) {
        ID3D12Resource& mask = *state.selectionMask.Get();
        recordBarrier(list, mask, kDrawing, kToneMapping);
        recordOutline(state, view);
        recordBarrier(list, mask, kToneMapping, kWaitingToDraw);
    }

    if (frame.ui != nullptr) {
        recordToolUi(state, *frame.ui, rtvAt(state, kBackBufferCount + backBufferIndex));
    }
    if (readback != nullptr) {
        recordBarrier(list, backBuffer, kDrawing, kCopying);
        recordCopy(list, backBuffer, *readback);
        recordBarrier(list, backBuffer, kCopying, kPresenting);
    } else {
        recordBarrier(list, backBuffer, kDrawing, kPresenting);
    }

    list.EndQuery(state.timestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, firstTimestamp + 1);
    list.ResolveQueryData(state.timestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, firstTimestamp,
                          kTimestampsPerFrame, state.timestampReadback.Get(),
                          sizeof(UINT64) * firstTimestamp);
    slot.hasTimestamps = true;

    if (const HRESULT result = list.Close(); FAILED(result)) {
        return std::unexpected(frameFailure(state, "ID3D12GraphicsCommandList::Close", result));
    }
    return {};
}

// Resizes the swap chain to the window if needed. Returns false if the window has no pixels, so
// there is nothing to draw this frame.
std::expected<bool, Error> prepareSwapChain(detail::RendererState& state) {
    const glm::ivec2 pixelSize = state.window->pixelSize();
    if (pixelSize.x <= 0 || pixelSize.y <= 0) {
        return false;
    }
    if (pixelSize != state.swapChainSize) {
        if (auto resized = resizeSwapChain(state, pixelSize); !resized) {
            return std::unexpected(resized.error());
        }
    }
    return true;
}

// The GPU time of the slot's previous frame, from its timestamps, if it has any that have not been
// read. The GPU must have finished that frame.
std::expected<std::optional<std::chrono::nanoseconds>, Error>
readGpuTime(detail::RendererState& state, detail::FrameSlot& slot, UINT slotIndex) {
    if (!slot.hasTimestamps) {
        return std::nullopt;
    }
    slot.hasTimestamps = false;

    const std::size_t firstByte = sizeof(UINT64) * slotIndex * kTimestampsPerFrame;
    const D3D12_RANGE readRange{.Begin = firstByte,
                                .End = firstByte + (sizeof(UINT64) * kTimestampsPerFrame)};
    void* mapped = nullptr;
    if (const HRESULT result = state.timestampReadback->Map(0, &readRange, &mapped);
        FAILED(result)) {
        return std::unexpected(frameFailure(state, "ID3D12Resource::Map", result));
    }
    std::array<UINT64, kTimestampsPerFrame> ticks{};
    std::memcpy(ticks.data(), static_cast<const std::byte*>(mapped) + firstByte, sizeof(ticks));
    // An empty written range tells Direct3D the CPU wrote nothing.
    const D3D12_RANGE writtenRange{.Begin = 0, .End = 0};
    state.timestampReadback->Unmap(0, &writtenRange);

    // Both come from the same queue, so the second is never earlier unless the values are
    // meaningless, as after device loss.
    if (ticks.at(1) < ticks.at(0) || state.timestampFrequency == 0) {
        return std::nullopt;
    }
    // In double, as ticks times a billion can overflow 64 bits after a long run.
    const double seconds = static_cast<double>(ticks.at(1) - ticks.at(0)) /
                           static_cast<double>(state.timestampFrequency);
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::duration<double>(seconds));
}

// What the slot's previous frame picked, if it picked a pixel whose answer has not been reported.
// The GPU must have finished that frame.
std::expected<std::optional<std::uint32_t>, Error>
readPick(detail::RendererState& state, detail::FrameSlot& slot, UINT slotIndex) {
    if (!slot.hasPick) {
        return std::nullopt;
    }
    slot.hasPick = false;
    if (!slot.pickCopied) {
        return 0U;
    }
    const auto firstByte = static_cast<std::size_t>(kPickReadbackStride * slotIndex);
    const D3D12_RANGE readRange{.Begin = firstByte, .End = firstByte + sizeof(std::uint32_t)};
    void* mapped = nullptr;
    if (const HRESULT result = state.pickReadback->Map(0, &readRange, &mapped); FAILED(result)) {
        return std::unexpected(frameFailure(state, "ID3D12Resource::Map", result));
    }
    std::uint32_t picked = 0;
    std::memcpy(&picked, static_cast<const std::byte*>(mapped) + firstByte, sizeof(picked));
    // An empty written range tells Direct3D the CPU wrote nothing.
    const D3D12_RANGE writtenRange{.Begin = 0, .End = 0};
    state.pickReadback->Unmap(0, &writtenRange);
    return picked;
}

// Records, submits, and presents one frame, with an optional copy for a frame capture. Returns
// the GPU time of the frame the same frame slot held before, and what it picked, if it has either;
// the report's wait time is left for the caller.
std::expected<FrameReport, Error> submitFrame(detail::RendererState& state, const FrameDesc& frame,
                                              const Readback* readback) {
    REAL_ASSERT(frame.ui == nullptr || state.toolUi != nullptr,
                "FrameDesc::ui needs a renderer created with RendererDesc::toolUi");
    const auto slotIndex = static_cast<UINT>(state.frameNumber % kFramesInFlight);
    detail::FrameSlot& slot = state.frames.at(slotIndex);
    // Until the GPU has finished the slot's previous frame, it may still read the slot's command
    // allocator.
    state.waitForFence(slot.fenceValue);
    state.freeFinishedResources();
    const auto gpuTime = readGpuTime(state, slot, slotIndex);
    if (!gpuTime) {
        return std::unexpected(gpuTime.error());
    }
    const auto picked = readPick(state, slot, slotIndex);
    if (!picked) {
        return std::unexpected(picked.error());
    }
    if (auto recorded = recordFrame(state, slot, slotIndex, frame, readback); !recorded) {
        return std::unexpected(recorded.error());
    }

    const std::array<ID3D12CommandList*, 1> lists{state.commandList.Get()};
    state.queue->ExecuteCommandLists(static_cast<UINT>(lists.size()), lists.data());

    // With a sync interval of 1, Present waits for the display's next refresh once the swap
    // chain's queue of frames is full, which paces the main loop. With 0 it does not wait, and
    // without DXGI_PRESENT_ALLOW_TEARING the display still shows only whole frames
    // (docs/adr/0020-turning-vsync-off.md).
    const UINT syncInterval = frame.vsync ? 1 : 0;
    const auto presentStart = std::chrono::steady_clock::now();
    const HRESULT presented = state.swapChain->Present(syncInterval, 0);
    state.waitTime += std::chrono::steady_clock::now() - presentStart;
    state.debugLayer.logDxgiMessages();
    if (FAILED(presented)) {
        return std::unexpected(frameFailure(state, "IDXGISwapChain::Present", presented));
    }

    ++state.lastFenceValue;
    if (const HRESULT result = state.queue->Signal(state.fence.Get(), state.lastFenceValue);
        FAILED(result)) {
        return std::unexpected(frameFailure(state, "ID3D12CommandQueue::Signal", result));
    }
    slot.fenceValue = state.lastFenceValue;
    ++state.frameNumber;
    return FrameReport{.gpuTime = *gpuTime, .pickedObject = *picked};
}

} // namespace

std::expected<Renderer, Error> Renderer::create(const platform::Window& window,
                                                const RendererDesc& desc) {
    REAL_ASSERT(desc.shadowMapSize > 0 &&
                    std::has_single_bit(static_cast<unsigned int>(desc.shadowMapSize)) &&
                    desc.shadowMapSize <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION,
                "the shadow map's size must be a power of two, at most 16384");
    auto state = std::make_unique<detail::RendererState>();
    state->window = &window;

    if constexpr (kValidate) {
        state->debugLayer = detail::DebugLayer::enable(desc.gpuBasedValidation);
    } else if (desc.gpuBasedValidation) {
        REAL_LOG_WARN(Render, "GPU-based validation needs a build with assertions enabled; "
                              "it stays off");
    }

    if (const HRESULT result =
            CreateDXGIFactory2(state->debugLayer.factoryFlags(), IID_PPV_ARGS(&state->factory));
        FAILED(result)) {
        REAL_LOG_ERROR(Render, "CreateDXGIFactory2 failed: {}", describe(result));
        return std::unexpected(Error::DeviceCreationFailed);
    }

    auto adapters = probeAdapters(*state->factory.Get());
    if (!adapters) {
        return std::unexpected(Error::DeviceCreationFailed);
    }
    std::vector<AdapterCandidate> candidates;
    candidates.reserve(adapters->size());
    for (const ProbedAdapter& probed : *adapters) {
        candidates.push_back(probed.candidate);
    }
    const std::optional<std::size_t> chosen = selectAdapter(candidates);
    logAdapters(*adapters, chosen);
    if (!chosen) {
        return std::unexpected(Error::NoSuitableAdapter);
    }

    ProbedAdapter& adapter = adapters->at(*chosen);
    state->device = std::move(adapter.device);
    state->debugLayer.attach(*state->device.Get());
    if (auto queue = createQueue(*state); !queue) {
        return std::unexpected(queue.error());
    }
    if (auto frames = createFrameResources(*state); !frames) {
        return std::unexpected(frames.error());
    }
    if (auto swapChain = createSwapChain(*state); !swapChain) {
        state->debugLayer.logDxgiMessages();
        return std::unexpected(swapChain.error());
    }
    if (auto drawing = createDrawingResources(*state); !drawing) {
        return std::unexpected(drawing.error());
    }
    if (auto hdr = createHdrTarget(*state, state->swapChainSize); !hdr) {
        REAL_LOG_ERROR(Render, "could not create the high dynamic range target: {}",
                       describe(hdr.error()));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    if (auto ids = createIdTarget(*state, state->swapChainSize); !ids) {
        REAL_LOG_ERROR(Render, "could not create the ID target: {}", describe(ids.error()));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    if (auto mask = createSelectionMask(*state, state->swapChainSize); !mask) {
        REAL_LOG_ERROR(Render, "could not create the selection mask: {}", describe(mask.error()));
        return std::unexpected(Error::PipelineCreationFailed);
    }
    if (auto readback = createPickReadback(*state); !readback) {
        return std::unexpected(readback.error());
    }
    if (auto shadowMap = createShadowMap(*state, desc.shadowMapSize); !shadowMap) {
        return std::unexpected(shadowMap.error());
    }
    if (auto constants = createFrameConstants(*state); !constants) {
        return std::unexpected(constants.error());
    }
    if (auto defaults = createDefaultTextures(*state); !defaults) {
        return std::unexpected(defaults.error());
    }
    if (auto table = createBrdfLookupTable(*state); !table) {
        return std::unexpected(table.error());
    }
    if (desc.toolUi) {
        auto toolUi = detail::ToolUiBackend::create(
            *state->device.Get(), *state->queue.Get(), *state->shaderHeap.Get(), 0,
            static_cast<UINT>(kFramesInFlight), kToolUiViewFormat);
        if (!toolUi) {
            return std::unexpected(toolUi.error());
        }
        state->toolUi = std::move(*toolUi);
    }

    logRuntime(*state->device.Get());
    REAL_LOG_INFO(Render, "using {} ({} MiB dedicated video memory, driver {})",
                  adapter.candidate.name, adapter.dedicatedVideoMemory / kMebibyte,
                  driverVersion(*adapter.adapter.Get()));
    REAL_LOG_INFO(Render,
                  "validation: Direct3D 12 debug layer {}, GPU-based validation {}, DXGI "
                  "debug layer {}",
                  state->debugLayer.d3d12Enabled() ? "on" : "off",
                  state->debugLayer.gpuBasedValidationEnabled() ? "on" : "off",
                  state->debugLayer.dxgiEnabled() ? "on" : "off");
    state->debugLayer.logDxgiMessages();

    return Renderer{std::move(state)};
}

Renderer::Renderer(std::unique_ptr<detail::RendererState> state) noexcept
    : m_state(std::move(state)) {}

Renderer::Renderer(Renderer&& other) noexcept = default;
Renderer& Renderer::operator=(Renderer&& other) noexcept = default;
Renderer::~Renderer() = default;

std::expected<FrameReport, Error> Renderer::renderFrame(const FrameDesc& frame) {
    REAL_ASSERT(m_state != nullptr, "renderFrame on a moved-from renderer");
    detail::RendererState& state = *m_state;
    state.waitTime = std::chrono::nanoseconds{0};

    const auto drawable = prepareSwapChain(state);
    if (!drawable) {
        return std::unexpected(drawable.error());
    }
    if (!*drawable) {
        return FrameReport{.gpuTime = std::nullopt, .waitTime = state.waitTime};
    }
    auto report = submitFrame(state, frame, nullptr);
    if (report) {
        report->waitTime = state.waitTime;
    }
    return report;
}

std::expected<FrameCapture, Error> Renderer::captureFrame(const FrameDesc& frame) {
    REAL_ASSERT(m_state != nullptr, "captureFrame on a moved-from renderer");
    detail::RendererState& state = *m_state;
    state.waitTime = std::chrono::nanoseconds{0};

    const auto drawable = prepareSwapChain(state);
    if (!drawable) {
        return std::unexpected(drawable.error());
    }
    if (!*drawable) {
        return FrameCapture{.pixelSize = {0, 0},
                            .pixels = {},
                            .report = {.gpuTime = std::nullopt, .waitTime = state.waitTime}};
    }
    const auto readback = createReadback(state);
    if (!readback) {
        return std::unexpected(readback.error());
    }
    const auto report = submitFrame(state, frame, &*readback);
    if (!report) {
        return std::unexpected(report.error());
    }
    state.waitForFence(state.lastFenceValue);
    return readPixels(state, *readback).transform([&state, &report](FrameCapture capture) {
        capture.report = *report;
        capture.report.waitTime = state.waitTime;
        return capture;
    });
}

std::expected<Mesh, Error> Renderer::createMesh(std::span<const Vertex> vertices,
                                                std::span<const std::uint32_t> indices) {
    REAL_ASSERT(m_state != nullptr, "createMesh on a moved-from renderer");
    REAL_ASSERT(!vertices.empty(), "a mesh needs at least one vertex");
    REAL_ASSERT(!indices.empty() && indices.size() % 3 == 0,
                "a mesh's indices must form at least one whole triangle");
    // Descriptors and index buffer views count in 32-bit numbers.
    REAL_ASSERT(vertices.size_bytes() + indices.size_bytes() <=
                std::numeric_limits<std::uint32_t>::max());
    REAL_ASSERT(std::ranges::all_of(
                    indices, [&vertices](std::uint32_t index) { return index < vertices.size(); }),
                "every index must pick one of the mesh's vertices");
    detail::RendererState& state = *m_state;
    return uploadMesh(state, vertices, indices).transform([&state](auto mesh) {
        ++state.liveResourceCount;
        return Mesh{std::move(mesh)};
    });
}

std::expected<Texture, Error> Renderer::createTexture(const TextureDesc& desc) {
    REAL_ASSERT(m_state != nullptr, "createTexture on a moved-from renderer");
    REAL_ASSERT(desc.size.x >= 1 && desc.size.y >= 1 &&
                    desc.size.x <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION &&
                    desc.size.y <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION,
                "a texture's width and height must each be from 1 to 16384 pixels");
    REAL_ASSERT(desc.mips.size() == mipCount(desc.size),
                "a texture needs its whole mip chain, down to 1x1");
    for (const auto& [level, mip] : std::views::enumerate(desc.mips)) {
        const glm::ivec2 size = mipSize(desc.size, static_cast<std::size_t>(level));
        REAL_ASSERT(mip.size() == static_cast<std::size_t>(size.x) *
                                      static_cast<std::size_t>(size.y) * kTextureBytesPerPixel,
                    "each mip level must hold four bytes for each of its pixels");
    }
    detail::RendererState& state = *m_state;
    return uploadTexture(state, desc).transform([&state](auto texture) {
        ++state.liveResourceCount;
        return Texture{std::move(texture)};
    });
}

std::expected<Environment, Error> Renderer::createEnvironment(const EnvironmentDesc& desc) {
    REAL_ASSERT(m_state != nullptr, "createEnvironment on a moved-from renderer");
    REAL_ASSERT(desc.size.x >= 1 && desc.size.y >= 1 &&
                    desc.size.x <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION &&
                    desc.size.y <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION,
                "a panorama's width and height must each be from 1 to 16384 pixels");
    REAL_ASSERT(desc.pixels.size() == static_cast<std::size_t>(desc.size.x) *
                                          static_cast<std::size_t>(desc.size.y) * 3,
                "a panorama has three floats for each of its pixels");
    REAL_ASSERT(desc.illuminance > 0.0F && std::isfinite(desc.illuminance),
                "an environment's illuminance must be positive");
    REAL_ASSERT(desc.luminanceCeiling > 0.0F, "the luminance ceiling must be positive");
    std::vector<float> pixels(desc.pixels.begin(), desc.pixels.end());
    clampLuminance(pixels, desc.luminanceCeiling);
    const float measured = upwardIlluminance(desc.size, pixels);
    REAL_ASSERT(measured > 0.0F, "a panorama must give a surface facing up some light");
    detail::RendererState& state = *m_state;
    return buildEnvironment(state, desc.size, pixels, desc.illuminance / measured)
        .transform([&state](auto environment) {
            ++state.liveResourceCount;
            return Environment{std::move(environment)};
        });
}

Environment::Environment(std::unique_ptr<detail::EnvironmentState> state) noexcept
    : m_state(std::move(state)) {}

Environment::Environment(Environment&& other) noexcept = default;

Environment& Environment::operator=(Environment&& other) noexcept {
    if (this != &other) {
        release();
        m_state = std::move(other.m_state);
    }
    return *this;
}

Environment::~Environment() {
    release();
}

void Environment::release() noexcept {
    if (m_state != nullptr) {
        m_state->owner->retire(m_state->cubes);
        m_state.reset();
    }
}

const detail::EnvironmentState& detail::environmentState(const Environment& environment) noexcept {
    REAL_ASSERT(environment.m_state != nullptr, "a moved-from environment cannot be drawn");
    return *environment.m_state;
}

Mesh::Mesh(std::unique_ptr<detail::MeshState> state) noexcept : m_state(std::move(state)) {}

Mesh::Mesh(Mesh&& other) noexcept = default;

Mesh& Mesh::operator=(Mesh&& other) noexcept {
    if (this != &other) {
        release();
        m_state = std::move(other.m_state);
    }
    return *this;
}

Mesh::~Mesh() {
    release();
}

void Mesh::release() noexcept {
    if (m_state != nullptr) {
        std::array held{detail::HeldResource{.resource = std::move(m_state->buffer),
                                             .descriptor = m_state->vertexDescriptor}};
        m_state->owner->retire(held);
        m_state.reset();
    }
}

const detail::MeshState& detail::meshState(const Mesh& mesh) noexcept {
    REAL_ASSERT(mesh.m_state != nullptr, "a moved-from mesh cannot be drawn");
    return *mesh.m_state;
}

Texture::Texture(std::unique_ptr<detail::TextureState> state) noexcept
    : m_state(std::move(state)) {}

Texture::Texture(Texture&& other) noexcept = default;

Texture& Texture::operator=(Texture&& other) noexcept {
    if (this != &other) {
        release();
        m_state = std::move(other.m_state);
    }
    return *this;
}

Texture::~Texture() {
    release();
}

void Texture::release() noexcept {
    if (m_state != nullptr) {
        std::array held{detail::HeldResource{.resource = std::move(m_state->texture),
                                             .descriptor = m_state->descriptor}};
        m_state->owner->retire(held);
        m_state.reset();
    }
}

std::expected<std::vector<glm::vec2>, Error> detail::readBrdfLookupTable(Renderer& renderer) {
    REAL_ASSERT(renderer.m_state != nullptr, "readBrdfLookupTable on a moved-from renderer");
    RendererState& state = *renderer.m_state;
    constexpr std::array<UINT, 1> kSubresources{0};
    return readSubresources(state, *state.brdfLookupTable.Get(), kSubresources)
        .transform([](const std::vector<std::byte>& bytes) {
            std::vector<glm::vec2> texels;
            texels.reserve(bytes.size() / sizeof(std::uint32_t));
            for (std::size_t offset = 0; offset < bytes.size(); offset += sizeof(std::uint32_t)) {
                // Each texel is two 16-bit floats, red in the lower half.
                std::uint32_t packed = 0;
                std::memcpy(&packed, std::span{bytes}.subspan(offset, sizeof(packed)).data(),
                            sizeof(packed));
                texels.push_back(glm::unpackHalf2x16(packed));
            }
            return texels;
        });
}

std::expected<std::vector<glm::vec4>, Error>
detail::readEnvironmentCube(Renderer& renderer, const Environment& environment,
                            EnvironmentCube cube, int mipLevel) {
    REAL_ASSERT(renderer.m_state != nullptr, "readEnvironmentCube on a moved-from renderer");
    REAL_ASSERT(environment.m_state != nullptr, "a moved-from environment cannot be read");
    RendererState& state = *renderer.m_state;
    REAL_ASSERT(environment.m_state->owner == &state, "the environment must be this renderer's");
    ID3D12Resource& texture =
        *environment.m_state->cubes.at(static_cast<std::size_t>(cube)).resource.Get();
    const UINT mipLevels = texture.GetDesc().MipLevels;
    REAL_ASSERT(mipLevel >= 0 && std::cmp_less(mipLevel, mipLevels),
                "the cubemap has no such mip level");
    std::array<UINT, kCubeFaceCount> subresources{};
    for (UINT face = 0; face < kCubeFaceCount; ++face) {
        // Subresources count every level of the first face, then of the next.
        subresources.at(face) = static_cast<UINT>(mipLevel) + (face * mipLevels);
    }
    return readSubresources(state, texture, subresources)
        .transform([](const std::vector<std::byte>& bytes) {
            std::vector<glm::vec4> texels;
            texels.reserve(bytes.size() / sizeof(std::uint64_t));
            for (std::size_t offset = 0; offset < bytes.size(); offset += sizeof(std::uint64_t)) {
                // Each texel is four 16-bit floats, red in the lowest bits.
                std::uint64_t packed = 0;
                std::memcpy(&packed, std::span{bytes}.subspan(offset, sizeof(packed)).data(),
                            sizeof(packed));
                texels.push_back(glm::unpackHalf4x16(packed));
            }
            return texels;
        });
}

const detail::TextureState& detail::textureState(const Texture& texture) noexcept {
    REAL_ASSERT(texture.m_state != nullptr, "a moved-from texture cannot be drawn with");
    return *texture.m_state;
}

} // namespace real::render
