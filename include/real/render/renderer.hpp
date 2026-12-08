#ifndef REAL_RENDER_RENDERER_HPP
#define REAL_RENDER_RENDERER_HPP

#include "real/render/camera.hpp"
#include "real/render/error.hpp"

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// Declared, not included: only an application that draws the tool UI needs ImGui's headers.
struct ImDrawData;

namespace real::platform {
class Window;
} // namespace real::platform

namespace real::render {

class Environment;
class Mesh;
class Renderer;
class Texture;

namespace detail {
// Holds the Direct3D 12 objects. Defined in renderer.cpp, so that this header needs no Windows or
// Direct3D headers (docs/adr/0007-direct3d-12-on-windows.md).
struct RendererState;
// A mesh's GPU memory and descriptor, also defined in renderer.cpp.
struct MeshState;
// The renderer reads a mesh's state through this when it draws it.
[[nodiscard]] const MeshState& meshState(const Mesh& mesh) noexcept;
// A texture's GPU memory and descriptor, also defined in renderer.cpp.
struct TextureState;
// The renderer reads a texture's state through this when it draws with it.
[[nodiscard]] const TextureState& textureState(const Texture& texture) noexcept;

// The number of texels along each side of the split sum's BRDF lookup table
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md).
inline constexpr int kBrdfLookupTableSize = 128;
// For tests: the renderer's BRDF lookup table, copied back from the GPU, row by row from roughness
// 0, each row from N·V 0, with the scale applied to F0 in x and the bias in y. Returns once the
// GPU has finished every frame submitted before. Fails with ResourceCreationFailed or DeviceLost,
// as Renderer::createTexture() does.
[[nodiscard]] std::expected<std::vector<glm::vec2>, Error> readBrdfLookupTable(Renderer& renderer);

// An environment's cubemaps, also defined in renderer.cpp.
struct EnvironmentState;
// The renderer reads an environment's state through this when it draws with it.
[[nodiscard]] const EnvironmentState& environmentState(const Environment& environment) noexcept;
// The sizes of an environment's cubemaps, in texels along each side of each face, and how many mip
// levels the specular one has (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md). The
// source has a full mip chain, down to 1 × 1.
inline constexpr int kEnvironmentSourceSize = 1024;
inline constexpr int kEnvironmentSpecularSize = 256;
inline constexpr int kEnvironmentSpecularMipCount = 6;
inline constexpr int kEnvironmentIrradianceSize = 32;
// One of an environment's cubemaps.
enum class EnvironmentCube : std::uint8_t { Source, Specular, Irradiance };
// For tests: one mip level of one of the environment's cubemaps, copied back from the GPU, its six
// faces one after another in Direct3D's order, +X, −X, +Y, −Y, +Z, −Z, each row by row from the
// top, with alpha in w. src/render/shaders/environment.hlsl says which direction each texel sees.
// The level must exist. Returns and fails as readBrdfLookupTable() does.
[[nodiscard]] std::expected<std::vector<glm::vec4>, Error>
readEnvironmentCube(Renderer& renderer, const Environment& environment, EnvironmentCube cube,
                    int mipLevel);
} // namespace detail

struct RendererDesc {
    // Has the GPU check shader resource accesses as well. Much slower; only takes effect in builds
    // with assertions enabled, where the debug layer is on.
    bool gpuBasedValidation = false;
    // Starts ImGui's Direct3D 12 backend, so that frames can draw the tool UI (FrameDesc::ui). The
    // tool UI context must already exist, and must outlive the renderer
    // (docs/adr/0015-dear-imgui-for-the-tool-ui.md).
    bool toolUi = false;
    // The number of texels along each side of each cascade's shadow map (see CONTEXT.md), which the
    // renderer creates with it and keeps for as long as it lives: 4 bytes per texel, so 64 MiB for
    // the four cascades at the default. A size that is not a power of two, or above 16384, is a
    // programmer error (docs/adr/0028-directional-light-shadows.md).
    int shadowMapSize = 2048;
};

// One corner of a mesh's triangles. The renderer copies it to the GPU byte for byte, so its layout
// is fixed: 48 bytes, tightly packed (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md,
// docs/adr/0027-mikktspace-for-tangents.md).
struct Vertex {
    // In the mesh's local space, in metres (docs/adr/0014-camera-and-transforms-on-the-gpu.md).
    glm::vec3 position{0.0F, 0.0F, 0.0F};
    // The direction the surface faces at this corner, in local space, one unit long.
    glm::vec3 normal{0.0F, 0.0F, 0.0F};
    // Where this corner lies on a texture: (0, 0) is the texture's top left, (1, 1) its bottom
    // right.
    glm::vec2 uv{0.0F, 0.0F};
    // The axes of the normal texture at this corner (see Material::normalTexture): xyz is the
    // direction of increasing u, in local space, one unit long and perpendicular to the normal;
    // w, +1 or -1, makes cross(normal, xyz) × w the bitangent, the direction up the texture,
    // towards decreasing v. A mesh drawn without a normal texture still needs one perpendicular
    // to the normal, but which way it points does not matter.
    glm::vec4 tangent{1.0F, 0.0F, 0.0F, 1.0F};
};

// Triangles the renderer keeps on the GPU (see "mesh" in CONTEXT.md), made by
// Renderer::createMesh(). The application owns it and lets it go by destroying it; the renderer
// then frees its GPU memory once no frame in flight can still be drawing it, so destroying a mesh
// right after a frame that drew it is safe. A mesh must be destroyed before the renderer that made
// it: destroying a renderer while meshes it made still exist fails an assertion. Moving a mesh, or
// the renderer, keeps it usable; a moved-from mesh can only be destroyed or assigned to.
class Mesh {
  public:
    Mesh(Mesh&& other) noexcept;
    Mesh& operator=(Mesh&& other) noexcept;
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    ~Mesh();

  private:
    friend class Renderer;
    friend const detail::MeshState& detail::meshState(const Mesh& mesh) noexcept;

    explicit Mesh(std::unique_ptr<detail::MeshState> state) noexcept;
    // Hands the GPU memory to the renderer that made it, to free when the GPU is done with it.
    void release() noexcept;

    // Empty once moved from.
    std::unique_ptr<detail::MeshState> m_state;
};

// What a texture's red, green and blue channels hold; alpha is always linear.
enum class ColorEncoding : std::uint8_t {
    // sRGB-encoded colour, such as a base colour. Sampling decodes it to linear before filtering.
    Srgb,
    // Linear numbers that are not a colour, such as metallic and roughness, sampled as they are.
    Linear,
};

// The pixels of a texture to create, as Renderer::createTexture() takes them.
struct TextureDesc {
    // The width and height of the largest mip level, in pixels, each at least 1.
    glm::ivec2 size{0, 0};
    // The whole mip chain, largest first, as asset::Image holds it: each level halves the previous
    // one's width and height, rounded down and at least 1, down to a last level of 1x1. Each level
    // is four bytes per pixel, red, green, blue, alpha, encoded as `encoding` says, row by row
    // from the top, with no padding between rows. Borrowed only for the call.
    // The initializer lets a texture be described as {.size = ...} without clang warning that
    // mips is missing; clang-tidy calls it redundant.
    std::span<const std::span<const std::byte>> mips{}; // NOLINT(readability-redundant-member-init)
    ColorEncoding encoding = ColorEncoding::Srgb;
};

// An image the renderer keeps on the GPU with its mip levels, to sample while drawing (see
// "texture" in CONTEXT.md), made by Renderer::createTexture(). Its lifetime rules are a mesh's:
// the application owns it, may destroy it right after a frame that drew with it, and must destroy
// it before the renderer that made it. Moving a texture, or the renderer, keeps it usable; a
// moved-from texture can only be destroyed or assigned to.
class Texture {
  public:
    Texture(Texture&& other) noexcept;
    Texture& operator=(Texture&& other) noexcept;
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    ~Texture();

  private:
    friend class Renderer;
    friend const detail::TextureState& detail::textureState(const Texture& texture) noexcept;

    explicit Texture(std::unique_ptr<detail::TextureState> state) noexcept;
    // Hands the GPU memory to the renderer that made it, to free when the GPU is done with it.
    void release() noexcept;

    // Empty once moved from.
    std::unique_ptr<detail::TextureState> m_state;
};

// The panorama an environment is made from, and how bright the environment is to be, as
// Renderer::createEnvironment() takes them
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md).
struct EnvironmentDesc {
    // The panorama's width and height, in pixels, each from 1 to 16384.
    glm::ivec2 size{0, 0};
    // The panorama's pixels, as asset::HdrImage holds them: linear RGB, three floats per pixel,
    // none negative, row by row from the top, with no padding between rows. Which direction each
    // pixel sees is set out in docs/math-conventions.md. Their scale does not matter, since the
    // environment is scaled to the illuminance below. Borrowed only for the call.
    // The initializer lets an environment be described as {.size = ...} without clang warning that
    // pixels is missing; clang-tidy calls it redundant.
    std::span<const float> pixels{}; // NOLINT(readability-redundant-member-init)
    // The illuminance in lux the environment gives a surface facing straight up, along world +Y,
    // once the sun is clamped away. Positive. The default is AmbientLight's: a clear sky beside the
    // sun.
    float illuminance = 16'000.0F;
    // Every pixel whose luminance is above this ceiling, in the panorama's own units before it is
    // scaled, is dimmed to it, keeping its hue: otherwise a sun in the panorama would light the
    // scene a second time, beside the directional light and never shadowed. Positive. The default
    // clamps the sun's disc out of a sunny 2K Poly Haven sky, whose clear sky stays below about 1.1
    // while the sun reaches 135 000, and keeps light up to about ten times the sky's average, as
    // bright clouds are. It also keeps what is left of the sun within the 16-bit floats of the
    // environment's cubemaps at the default illuminance.
    float luminanceCeiling = 1.5F;
};

// An image of everything around the scene, prefiltered on the GPU for lighting (see "environment"
// in CONTEXT.md), made by Renderer::createEnvironment(). It holds three cubemaps of 16-bit floats:
// the scaled panorama itself with its mips, a specular one prefiltered for six roughnesses, and an
// irradiance one, about 68 MiB in all. Its lifetime rules are a mesh's: the application owns it,
// may destroy it right after a frame that used it, and must destroy it before the renderer that
// made it. Moving an environment, or the renderer, keeps it usable; a moved-from environment can
// only be destroyed or assigned to.
class Environment {
  public:
    Environment(Environment&& other) noexcept;
    Environment& operator=(Environment&& other) noexcept;
    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;
    ~Environment();

  private:
    friend class Renderer;
    friend const detail::EnvironmentState&
    detail::environmentState(const Environment& environment) noexcept;
    friend std::expected<std::vector<glm::vec4>, Error>
    detail::readEnvironmentCube(Renderer& renderer, const Environment& environment,
                                detail::EnvironmentCube cube, int mipLevel);

    explicit Environment(std::unique_ptr<detail::EnvironmentState> state) noexcept;
    // Hands the GPU memory to the renderer that made it, to free when the GPU is done with it.
    void release() noexcept;

    // Empty once moved from.
    std::unique_ptr<detail::EnvironmentState> m_state;
};

// How a material's coverage decides what of it is drawn (see "coverage", "cut-out" and
// "transparent" in CONTEXT.md, and docs/adr/0030-cut-out-and-transparent-materials.md).
enum class AlphaMode : std::uint8_t {
    // Drawn whole; coverage is ignored.
    Opaque,
    // Drawn only where coverage is at least the material's alpha cutoff, in the scene and in the
    // shadow map, so that it casts a shadow in its cut shape. Drawn with the opaque surfaces,
    // writing depth; what is left out shows whatever lies behind it.
    Cutout,
    // Blended over what is behind it by coverage: lit × coverage + behind × (1 − coverage), with
    // all of its light, highlights and emission too, multiplied by coverage. Drawn after the opaque
    // and cut-out surfaces and the environment, testing depth without writing it, farthest first
    // as FrameDesc::drawables says. It casts no shadow, but is shadowed.
    Transparent,
};

// How a drawable's surface looks (see "material" in CONTEXT.md), in glTF's metallic-roughness
// terms, which FrameDesc's lighting formula uses. Its defaults are glTF's.
struct Material {
    // Linear, not sRGB-encoded. A dielectric's diffuse colour, a metal's specular colour. Alpha,
    // times the base colour texture's alpha, is the surface's coverage, which alphaMode uses.
    glm::vec4 baseColor{1.0F, 1.0F, 1.0F, 1.0F};
    // Multiplies the base colour where the mesh's texture coordinates sample it, filtered between
    // texels and mip levels, repeating outside 0 to 1. Without one, the base colour is used as it
    // is. Borrowed only until renderFrame() or captureFrame() returns; it must have been made by
    // the renderer that draws it, with ColorEncoding::Srgb.
    const Texture* baseColorTexture = nullptr;
    // From 0, a dielectric such as plastic, stone or wood, to 1, a bare metal; values between
    // stand for a mix, such as rust on metal. A value outside 0 to 1 is a programmer error, as it
    // is for roughness.
    float metallic = 1.0F;
    // From 0, a smooth surface with sharp highlights, to 1, a rough one whose highlights spread
    // wide. Values below 0.045 are drawn as 0.045, where a highlight is already a point.
    float roughness = 1.0F;
    // Multiplies roughness by its green channel and metallic by its blue one, as glTF lays them
    // out, sampled like the base colour texture. Without one, the two are used as they are.
    // Borrowed like the base colour texture; it must have been made with ColorEncoding::Linear.
    const Texture* metallicRoughnessTexture = nullptr;
    // Light the surface gives off itself, added after it is lit and shown even in the dark: a
    // luminance in nits (cd/m²), linear, not sRGB-encoded, and not negative. A lit phone screen
    // is a few hundred nits; most surfaces give off none.
    glm::vec3 emissive{0.0F, 0.0F, 0.0F};
    // Multiplies the emissive luminance by its colour, sampled like the base colour texture.
    // Without one, the luminance is used as it is. Borrowed like the base colour texture; it must
    // have been made with ColorEncoding::Srgb.
    const Texture* emissiveTexture = nullptr;
    // How much of the ambient light reaches each point, in its red channel, from 0, none, to 1,
    // all: crevices and corners that the sky and the ground can hardly see are darker. It darkens
    // only the ambient light, never the directional one. Sampled like the base colour texture;
    // borrowed like it; it must have been made with ColorEncoding::Linear.
    const Texture* occlusionTexture = nullptr;
    // How far the occlusion texture darkens, from 0, not at all, to 1, fully: the ambient light
    // is multiplied by mix(1, occlusion, occlusionStrength). A value outside 0 to 1 is a
    // programmer error. Without a texture it changes nothing.
    float occlusionStrength = 1.0F;
    // Which way the surface faces at each point, relative to its mesh's normals: red, green and
    // blue hold x, y and z in the tangent space of the mesh's vertices (see Vertex::tangent), each
    // mapped from -1 to 1 onto 0 to 1, so that (128, 128, 255) faces along the vertex normal.
    // Sampled like the base colour texture; borrowed like it; it must have been made with
    // ColorEncoding::Linear. Without one, the renderer samples a 1x1 texture of (128, 128, 255).
    const Texture* normalTexture = nullptr;
    // Multiplies the normal texture's x and y before the normal is made one unit long again:
    // above 1 its bumps stand out more, below 1 less, and 0 flattens them.
    float normalScale = 1.0F;
    AlphaMode alphaMode = AlphaMode::Opaque;
    // The coverage below which a cut-out surface is not drawn, from 0 to 1; a value outside that
    // is a programmer error. Used only by AlphaMode::Cutout.
    float alphaCutoff = 0.5F;
    // Whether the surface is seen from behind as well as from its front (see "double-sided" and
    // "front face" in CONTEXT.md). A double-sided surface is drawn without culling, and its back
    // faces are lit as if they faced the other way: FrameDesc's Nv, T and B are all flipped there.
    // It casts a shadow whichever side faces the light; a single-sided one only from its front.
    bool doubleSided = false;
};

// A mesh drawn with a material where a transform places it, for one frame (see "drawable" in
// CONTEXT.md).
struct Drawable {
    // Borrowed only until renderFrame() or captureFrame() returns. It must have been made by the
    // renderer that draws it. A drawable without a mesh draws nothing.
    const Mesh* mesh = nullptr;
    // The initializer lets a drawable be described without clang warning that material is
    // missing; clang-tidy calls it redundant.
    Material material{}; // NOLINT(readability-redundant-member-init)
    // Maps the mesh's local space to world space.
    glm::mat4 transform{1.0F};
    // What picking answers for the drawable's pixels (see FrameDesc::pick), such as the ID of the
    // scene object it shows. 0 means none, as where nothing is drawn.
    std::uint32_t objectId = 0;
    // Draws an outline around the drawable (see "selection" in CONTEXT.md and
    // FrameDesc::drawables).
    bool selected = false;
};

// The outline drawn around selected drawables: its colour, linear, not sRGB-encoded, and how far
// it reaches from their silhouette, in pixels (docs/adr/0031-editing-scenes.md).
inline constexpr glm::vec3 kSelectionOutlineColor{1.0F, 0.4F, 0.0F};
inline constexpr int kSelectionOutlineWidth = 2;

// The frame's one directional light (see CONTEXT.md and
// docs/adr/0026-physically-based-shading-in-physical-light-units.md). The default is a clear sun
// from above and slightly in front of a camera looking along -Z.
struct DirectionalLight {
    // The way the light travels, in world space. Any length but zero, which is a programmer error.
    glm::vec3 direction{0.0F, -1.0F, -0.5F};
    // Linear, not sRGB-encoded, with each channel from 0 to 1: the light's tint, not its strength.
    glm::vec3 color{1.0F, 1.0F, 1.0F};
    // The light's strength: the illuminance in lux it gives a surface facing it, before the tint.
    // A clear sun gives about 100 000 lux, an overcast sky about 1000. Not negative.
    float illuminance = 100'000.0F;
};

// The frame's ambient light (see CONTEXT.md): light arriving from every direction at once,
// standing in for what the sky and the ground scatter back, so that the sides the directional
// light does not reach are not black. Each colour is linear, not sRGB-encoded, a luminance in nits
// (cd/m²) and not negative. The default pairs with DirectionalLight's to make a clear noon: a blue
// sky that gives a level surface about 16 000 lux, as a clear sky measures beside the sun, and a
// darker, warmer ground, much of it in the shade of what stands on it.
struct AmbientLight {
    // What a surface facing straight up, along world +Y (docs/math-conventions.md), sees.
    glm::vec3 sky{4000.0F, 5000.0F, 6500.0F};
    // What a surface facing straight down sees.
    glm::vec3 ground{2500.0F, 2200.0F, 1800.0F};
};

// How the directional light casts shadows in one frame
// (docs/adr/0028-directional-light-shadows.md). Each setting may change on any frame.
struct Shadows {
    // With shadows off, the renderer draws no shadow map and every point is lit as if nothing
    // blocked the directional light.
    bool enabled = true;
    // The shadow distance (see CONTEXT.md): how far in front of the camera, in metres, shadows
    // reach, measured along its line of sight. Beyond it everything is lit. The further it reaches,
    // the more of the scene the shadow maps' texels must cover, and the coarser shadows get. Finite
    // and beyond the camera's near plane, or it is a programmer error.
    float distance = 50.0F;
    // How the view between the camera's near plane and the shadow distance is split into four
    // cascades (see CONTEXT.md), each with a shadow map of its own: 0 spaces the splits evenly, 1
    // logarithmically, so that each cascade reaches the same multiple of its start, and values
    // between blend the two. The nearer the cascades crowd to the camera, the sharper shadows are
    // there and the coarser further away. From 0 to 1, or it is a programmer error.
    float splitBlend = 0.75F;
    // Tints each pixel a cascade covers with that cascade's colour, nearest first red, green, blue
    // and yellow, to see where the splits fall. A debugging aid: it changes the shaded colour.
    bool tintCascades = false;

    // How far the shadow pass pushes what it draws away from the light, so that a lit surface does
    // not shadow itself (see "shadow acne" in CONTEXT.md). Both are the rasterizer's depth bias:
    // the constant one in steps of the least precision a 32-bit float depth has at the drawn
    // triangle's depth, the slope-scaled one in multiples of how fast the triangle's depth changes
    // across one shadow-map texel, which is greatest where the light grazes the surface. Too much
    // of either detaches a shadow from the base of what casts it. Neither may be negative.
    int constantDepthBias = 0;
    float slopeScaledDepthBias = 2.0F;
    // How far, in texels of the shadow map of the cascade that covers it, the point looked up is
    // moved off its surface along the mesh's normal (before any normal texture), so that it sits
    // nearer the light than the surface's own depth in the shadow map. Not negative.
    float normalOffset = 1.0F;
    // The spacing, in shadow-map texels, of the 3 × 3 grid of comparisons whose average is the
    // shadow at a point: wider spreads a shadow's edge over more of the surface. Not negative; at 0
    // only the hardware's own 2 × 2 comparison softens the edge.
    float filterRadius = 1.0F;
};

// How the exposed scene, whose colours may be far brighter than the display can show, becomes the
// back buffer's colours (see "tone mapping" in CONTEXT.md).
enum class ToneMapper : std::uint8_t {
    // Khronos PBR Neutral: keeps colours as they are up to a threshold and compresses only the
    // highlights above it, so assets look as they were authored.
    PbrNeutral,
    // AgX: a film-like curve that compresses the whole range and desaturates the brightest
    // colours, for comparison.
    AgX,
    // Clips each channel at 1, as the display would; for checking shading against a formula.
    None,
};

// What the application wants in one frame.
struct FrameDesc {
    // Linear, not sRGB-encoded: what the back buffer shows where no drawable covers it and no
    // environment is shown, and behind transparent drawables where only they cover it, blended with
    // their tone mapped colour by their coverage. It is a colour for the display, not light in the
    // scene, so it is
    // neither exposed nor tone mapped; the back buffer's view encodes it
    // (docs/adr/0011-presenting-to-the-window.md).
    glm::vec4 clearColor{0.0F, 0.0F, 0.0F, 1.0F};
    // Where the drawables are seen from. The renderer fits its view to the window's shape.
    Camera camera{};
    // Drawn over the clear colour with a depth test, in this order
    // (docs/adr/0030-cut-out-and-transparent-materials.md):
    //   1. the shadow pass: every drawable but the transparent ones, which cast no shadows, into
    //      the shadow maps;
    //   2. the opaque and cut-out drawables, in any order: where triangles overlap, the nearer one
    //      covers the others, and of two at the same depth the one drawn first stays
    //      (docs/adr/0017-depth-buffer-with-reversed-z.md);
    //   3. the environment, where nothing yet covers a pixel;
    //   4. the transparent drawables, each blended over what is drawn before it, farthest first
    //      by how far the centre of its mesh's bounds, moved by its transform, lies in front of the
    //      camera along its line of sight, and in the order given here where that is equal. They
    //      are hidden by nearer opaque surfaces but hide nothing; triangles within one mesh are not
    //      sorted, so drawables that cross one another, or a concave mesh, may blend in the wrong
    //      order;
    //   5. tone mapping, over the clear colour where the scene leaves a pixel partly or wholly
    //      uncovered;
    //   6. the selection outline, if any drawable with a mesh is selected: every pixel that no
    //      selected drawable covers, but whose centre lies within kSelectionOutlineWidth pixels of
    //      the centre of one that does, becomes kSelectionOutlineColor. A selected drawable's
    //      pixels are those it would cover if it were drawn alone, as if opaque, cut-outs in their
    //      cut shape and culled as in the scene, so the outline shows, undimmed, where other
    //      drawables hide it. Frames without a selected drawable draw no outline
    //      (docs/adr/0031-editing-scenes.md).
    // Only front faces are drawn, and back faces too where the material is double-sided: a
    // transparent one's back faces first, then its front faces. A cut-out material's pixels are
    // drawn only where its coverage reaches its alpha cutoff. Borrowed only until renderFrame() or
    // captureFrame() returns.
    // The initializer lets a frame be described as {.clearColor = ...} without clang warning that
    // drawables is missing; clang-tidy calls it redundant.
    std::span<const Drawable> drawables{}; // NOLINT(readability-redundant-member-init)
    // Each pixel of a drawable is lit with glTF's metallic-roughness BRDF in physical units
    // (docs/adr/0026-physically-based-shading-in-physical-light-units.md). With N the way its
    // surface faces, V the way towards the camera, L the way towards the light, H the half vector
    // between V and L and R the reflection of V about N, all in world space, and the material's
    // inputs after their textures:
    //   n = normalTexture × 2 − 1, with n.xy × normalScale
    //   N = normalize(n.x × T + n.y × B + n.z × Nv)
    //   diffuse colour  c = baseColor × (1 − metallic)
    //   specular colour F0 = mix(0.04, baseColor, metallic)
    //   F = F0 + (1 − F0)(1 − V·H)^5, Schlick's Fresnel
    //   D = GGX distribution of N·H with α = roughness², Vis = height-correlated Smith visibility
    //   direct  = ((1 − F) × c / π + F × D × Vis) × light.color × light.illuminance × max(0, N·L)
    //             × shadow
    //   ambient = (c × sky(N) + sky(R) × envBRDF(F0, roughness, N·V)) × occlusion
    //             without an environment, and with one
    //   ambient = (c × irradiance(N) / π + specular(R, roughness) × envBRDF(F0, roughness, N·V))
    //             × occlusion
    //   emitted = emissive
    // where Nv is the mesh's normal, T its tangent made perpendicular to Nv and B = cross(Nv, T) ×
    // tangent.w, each between the triangle's corners and in world space, with a mirroring
    // transform flipping B as well, and a double-sided material's back faces flipping all three;
    // sky(X) = mix(ambient.ground, ambient.sky, X.y × 0.5 + 0.5);
    // irradiance(X) is the environment's irradiance cubemap, an illuminance in lux, and
    // specular(X, roughness) its specular cubemap, a luminance in nits, at level roughness × 5,
    // each sampled in direction X turned back by environmentYaw, linearly between texels and the
    // specular one between levels too, so that a uniform environment of L nits lights a surface as
    // an ambient light whose sky and ground are both L does;
    // envBRDF(F0, roughness, N·V) = F0 × table.r + table.g is the specular a uniform environment
    // reflects, where table is the split sum's BRDF lookup table: F × D × Vis × N·L from direct
    // above, integrated over the hemisphere of L by importance sampling when the renderer is
    // created, and sampled at (N·V, roughness), bilinearly between the centres of its 128 × 128
    // texels and clamped at its edges (docs/adr/0029-image-based-lighting-from-an-hdr-
    // environment.md); occlusion is
    // mix(1, occlusionTexture.r, occlusionStrength), and shadow is the average of a 3 × 3 grid of
    // comparisons with the shadow map of the nearest cascade whose slice of the view holds the
    // point, filterRadius texels apart, each the hardware's bilinear blend of the four texels
    // around it, each 1 where the shadow map records nothing nearer the light than the point and 0
    // where it does; the point compared is moved normalOffset of that cascade's texels along Nv
    // first. With shadows off, beyond the shadow distance and outside the shadow map it is 1.
    // Ambient and emitted light are never shadowed. The sum
    // direct + ambient + emitted is multiplied by the cascade's tint if Shadows::tintCascades is
    // set, then by the camera's exposureMultiplier(); a transparent material's is then blended by
    // its coverage, baseColor.a × the base colour texture's alpha, and the result tone mapped.
    DirectionalLight light{};
    AmbientLight ambient{};
    // What is seen around the scene
    // (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md). With an environment and
    // showEnvironment set, each pixel no drawable covers shows the environment's source cubemap,
    // its most detailed level filtered bilinearly, in the direction the camera sees through the
    // pixel, as if infinitely far away: it ignores where the camera is and turns only with it. That
    // luminance is exposed and tone mapped like a drawable's light. Otherwise those pixels show the
    // clear colour. Shown or not, it lights the drawables in place of the ambient light above, as
    // the formula there says. Borrowed only until renderFrame() or captureFrame()
    // returns; it must have been made by the renderer that draws it. Each of the three may change
    // on any frame.
    const Environment* environment = nullptr;
    // How far the environment is turned about world +Y, in radians: positive turns it
    // counterclockwise seen from above (docs/math-conventions.md), so that what it shows towards +X
    // without yaw it shows towards −Z at π/2. Finite.
    float environmentYaw = 0.0F;
    // Shows the environment behind the scene; without it the clear colour shows there.
    bool showEnvironment = true;
    // The directional light's shadows.
    Shadows shadows{};
    // How the exposed scene becomes the back buffer's colours. It may change on any frame.
    ToneMapper toneMapper = ToneMapper::PbrNeutral;
    // The tool UI, from tool_ui::Context::endFrame(), drawn over the drawables and the selection
    // outline; nothing if null.
    // Needs a renderer created with RendererDesc::toolUi. Unlike every other colour here, its
    // colours are sRGB-encoded, as ImGui makes them. Not const, because drawing it updates the
    // textures it points to.
    ImDrawData* ui = nullptr;
    // With vsync (see CONTEXT.md), presenting waits for the display, which paces the main loop to
    // its refresh rate. Without it, frames run as fast as the GPU and CPU allow and the display
    // shows the newest one at each refresh, without tearing. It may change on any frame
    // (docs/adr/0020-turning-vsync-off.md).
    bool vsync = true;
    // A pixel to pick (see "picking" in CONTEXT.md), in pixel size, from the window's top left;
    // nothing if empty. After the scene, the renderer then draws every drawable with a mesh into
    // an ID target of the window's pixel size, each pixel holding the objectId of the nearest
    // drawable there, or 0 where none is: transparent drawables as if they were opaque, cut-out
    // ones only where their coverage reaches their cutoff, and each culled as in the scene. It
    // copies the one pixel back, and a later call's FrameReport::pickedObject gives it. Frames
    // without a pixel to pick draw no ID target (docs/adr/0031-editing-scenes.md). A pixel outside
    // the window picks 0 without drawing; a frame that draws nothing, because the window has no
    // pixels, picks nothing at all. The initializer lets a frame be described without clang
    // warning that pick is missing; clang-tidy calls it redundant.
    std::optional<glm::ivec2> pick{}; // NOLINT(readability-redundant-member-init)
};

// What the renderer measured during one renderFrame() or captureFrame() call.
struct FrameReport {
    // The GPU time (see CONTEXT.md) of an earlier frame, one or two frames back, measured with
    // timestamp queries around all of its commands, tool UI included. A frame's GPU time is known
    // only once the GPU has finished it, which the call waits for before it reuses that frame's
    // resources, so each frame's GPU time is reported exactly once. Empty when no earlier frame
    // finished during the call, as in the first frames and while the window's pixel size is zero.
    std::optional<std::chrono::nanoseconds> gpuTime;
    // What the same earlier frame picked, if it was given FrameDesc::pick: the objectId of the
    // drawable nearest the camera at that pixel, or 0 if none covers it. Reported once, alongside
    // that frame's GPU time, so picking answers one or two frames after it is asked. The
    // initializer lets a report be described without clang warning that it is missing; clang-tidy
    // calls it redundant.
    std::optional<std::uint32_t> pickedObject{}; // NOLINT(readability-redundant-member-init)
    // How long the call was blocked, waiting for the GPU to finish an earlier frame or for the
    // display to take this one. The rest of the time between two frames is CPU time.
    std::chrono::nanoseconds waitTime{0};
};

// A frame capture (see CONTEXT.md): a back buffer's pixels as the display gets them.
struct FrameCapture {
    // The window's pixel size when the frame was rendered; zero if it had no pixels.
    glm::ivec2 pixelSize{0, 0};
    // Four bytes per pixel, red, green, blue, alpha, with the colour sRGB-encoded. Rows run from
    // the top of the window down, with no padding between them.
    std::vector<std::uint8_t> pixels;
    // What renderFrame() would have reported for the frame. Its wait includes waiting for the
    // GPU to finish the captured frame.
    FrameReport report;
};

// The owner of all GPU work for one window (see CONTEXT.md). It picks the adapter, creates the
// Direct3D 12 device and the window's swap chain, and presents a frame to the window on each
// renderFrame(). Destroying it waits until the GPU has finished its work.
//
// The renderer borrows the window it was created for: the window must be neither destroyed nor
// moved while the renderer exists. See docs/adr/0011-presenting-to-the-window.md. Every mesh,
// texture and environment it made must be destroyed before it is.
//
// In builds with assertions enabled, the Direct3D 12 debug layer is on and a validation warning or
// error fails an assertion (docs/adr/0012-validation-warnings-fail.md). An executable that creates
// a renderer must call real_use_agility_sdk() in CMake. See
// docs/adr/0010-graphics-device-initialization.md.
class Renderer {
  public:
    //   NoSuitableAdapter     no adapter meets the engine's baseline; each one's reasons are
    //                         logged
    //   DeviceCreationFailed     Direct3D 12 could not be started on the chosen adapter
    //   SwapChainCreationFailed  the window cannot be presented to, for example because it has
    //                            no operating-system window
    //   PipelineCreationFailed   the device could not create what drawing needs, ImGui's backend
    //                            included
    [[nodiscard]] static std::expected<Renderer, Error> create(const platform::Window& window,
                                                               const RendererDesc& desc = {});

    Renderer(Renderer&& other) noexcept;
    Renderer& operator=(Renderer&& other) noexcept;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    ~Renderer();

    // Records the frame, presents it, and returns once the CPU may describe the next one, with
    // what it measured. With vsync this paces the main loop to the display. While the window's
    // pixel size is zero, nothing is drawn and this succeeds. The swap chain follows the window's
    // pixel size by itself.
    //
    //   DeviceLost               the GPU stopped accepting work; the reason and DRED's report
    //                            are logged, and the renderer cannot be used any further
    //   SwapChainCreationFailed  the swap chain could not be resized to the window
    //   PipelineCreationFailed   the shadow pass could not be set up for the frame's new depth
    //                            bias, which is part of its pipeline state
    //   FrameFailed              a Direct3D call failed for another reason; it is logged
    [[nodiscard]] std::expected<FrameReport, Error> renderFrame(const FrameDesc& frame);

    // Like renderFrame(), and also returns a frame capture of what was presented. It waits until
    // the GPU has finished the frame, so it is slow: use it for tests and screenshots, not every
    // frame. While the window's pixel size is zero, it returns an empty capture. Fails as
    // renderFrame() does.
    [[nodiscard]] std::expected<FrameCapture, Error> captureFrame(const FrameDesc& frame);

    // Copies the triangles to GPU memory and returns once the copy has finished, so it is meant
    // for loading, not for every frame. Every three indices form one triangle, a front face if
    // its corners appear counterclockwise (see "front face" in CONTEXT.md); each index picks a
    // vertex. Both spans are borrowed only for the call. There must be at least one vertex and one
    // triangle, and every index must be less than the number of vertices.
    //
    //   ResourceCreationFailed  the GPU memory or a descriptor for the mesh could not be had,
    //                           for example because the GPU is out of memory; it is logged
    //   DeviceLost              the GPU stopped accepting work, as for renderFrame()
    [[nodiscard]] std::expected<Mesh, Error> createMesh(std::span<const Vertex> vertices,
                                                        std::span<const std::uint32_t> indices);

    // Copies the texture's mip levels to GPU memory and returns once the copy has finished, like
    // createMesh(). A size below 1 or above 16384 in either direction, a mip chain that is not
    // the whole chain TextureDesc describes, or a level whose byte count does not match its size
    // is a programmer error.
    //
    //   ResourceCreationFailed  the GPU memory or a descriptor for the texture could not be had;
    //                           it is logged
    //   DeviceLost              the GPU stopped accepting work, as for renderFrame()
    [[nodiscard]] std::expected<Texture, Error> createTexture(const TextureDesc& desc);

    // Makes an environment of the panorama and returns once the GPU has finished, so, like
    // createMesh(), it is meant for loading. On the CPU, it clamps a copy of the pixels with
    // clampLuminance() at desc.luminanceCeiling, measures them with upwardIlluminance() and scales
    // them by desc.illuminance over what it measured (real/render/panorama.hpp). A pixel brighter
    // than a 16-bit float holds, 65 504 nits, after scaling is then dimmed to it, keeping its hue,
    // and a warning is logged. On the GPU, it turns them into the environment's cubemaps, as
    // src/render/shaders/environment.hlsl describes, and logs how long that took. A description
    // that breaks a rule of EnvironmentDesc, or a panorama that once clamped gives a surface facing
    // up no light, is a programmer error.
    //
    //   PipelineCreationFailed  the compute pipelines that make it could not be created; it is
    //                           logged
    //   ResourceCreationFailed  the GPU memory or descriptors for the environment, or for making
    //                           it, could not be had; it is logged
    //   DeviceLost              the GPU stopped accepting work, as for renderFrame()
    [[nodiscard]] std::expected<Environment, Error> createEnvironment(const EnvironmentDesc& desc);

  private:
    friend std::expected<std::vector<glm::vec2>, Error>
    detail::readBrdfLookupTable(Renderer& renderer);
    friend std::expected<std::vector<glm::vec4>, Error>
    detail::readEnvironmentCube(Renderer& renderer, const Environment& environment,
                                detail::EnvironmentCube cube, int mipLevel);

    explicit Renderer(std::unique_ptr<detail::RendererState> state) noexcept;

    std::unique_ptr<detail::RendererState> m_state;
};

} // namespace real::render

#endif // REAL_RENDER_RENDERER_HPP
