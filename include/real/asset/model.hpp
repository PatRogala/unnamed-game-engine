#ifndef REAL_ASSET_MODEL_HPP
#define REAL_ASSET_MODEL_HPP

#include "real/asset/error.hpp"
#include "real/asset/image.hpp"

#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/vector_float2.hpp>
#include <glm/ext/vector_float3.hpp>
#include <glm/ext/vector_float4.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <vector>

namespace real::asset {

// One corner of a mesh's triangles. Laid out like real::render::Vertex, which the application
// copies it into; asset does not depend on render, so the code that copies between them checks that
// the two still match (docs/adr/0023-fastgltf-and-the-asset-subsystem.md).
struct Vertex {
    // In the mesh's local space, in metres.
    glm::vec3 position{0.0F, 0.0F, 0.0F};
    // The direction the surface faces at this corner, in local space, one unit long.
    glm::vec3 normal{0.0F, 0.0F, 0.0F};
    // Where this corner lies on an image: (0, 0) is its top left, (1, 1) its bottom right.
    glm::vec2 uv{0.0F, 0.0F};
    // The direction of increasing u along the surface (xyz, in local space, one unit long and
    // perpendicular to the normal), and the sign (w, +1 or -1) that makes cross(normal, xyz) × w
    // the bitangent, which points up the image, towards decreasing v. A normal texture's axes
    // are these, as glTF defines them (docs/adr/0027-mikktspace-for-tangents.md).
    glm::vec4 tangent{1.0F, 0.0F, 0.0F, 1.0F};
};

// Triangles in their own local space (see "mesh" in CONTEXT.md): every three indices make one
// triangle, counterclockwise seen from its front, and every index is less than vertices.size().
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    // Index into Model::materials.
    std::size_t material = 0;
};

// How a material's coverage, its base colour's alpha times its base colour image's alpha, decides
// what of it is drawn (docs/adr/0030-cut-out-and-transparent-materials.md). glTF calls these
// OPAQUE, MASK and BLEND.
enum class AlphaMode : std::uint8_t {
    // Drawn whole; coverage is ignored.
    Opaque,
    // Drawn only where coverage is at least the material's alpha cutoff.
    Cutout,
    // Blended over what is behind it by coverage.
    Transparent,
};

// How a surface looks (see "material" in CONTEXT.md), in glTF's metallic-roughness terms, with
// glTF's defaults.
struct Material {
    // Linear, not sRGB-encoded.
    glm::vec4 baseColor{1.0F, 1.0F, 1.0F, 1.0F};
    // Index into Model::images of the image that multiplies the base colour, sampled with the
    // vertices' uv. Its encoding is ColorEncoding::Srgb.
    std::optional<std::size_t> baseColorImage;
    // From 0, a dielectric, to 1, a metal.
    float metallic = 1.0F;
    // From 0, smooth, to 1, rough.
    float roughness = 1.0F;
    // Index into Model::images of the image whose green channel multiplies roughness and whose
    // blue channel multiplies metallic, sampled with the vertices' uv. Its encoding is
    // ColorEncoding::Linear.
    std::optional<std::size_t> metallicRoughnessImage;
    // The light the surface gives off itself: a luminance in nits (cd/m²), linear, not
    // sRGB-encoded. glTF's emissive factor has no unit, so loadModel() multiplies it by
    // kEmissiveLuminance and by the file's KHR_materials_emissive_strength, if it has one.
    glm::vec3 emissive{0.0F, 0.0F, 0.0F};
    // Index into Model::images of the image whose colour multiplies the emissive luminance,
    // sampled with the vertices' uv. Its encoding is ColorEncoding::Srgb.
    std::optional<std::size_t> emissiveImage;
    // Index into Model::images of the image whose red channel says how much of the ambient light
    // reaches each point, sampled with the vertices' uv. Its encoding is ColorEncoding::Linear.
    std::optional<std::size_t> occlusionImage;
    // How far the occlusion image darkens, from 0, not at all, to 1, fully.
    float occlusionStrength = 1.0F;
    // Index into Model::images of the image whose colour is, for each point, the direction the
    // surface faces in its vertices' tangent space, each channel mapped from -1 to 1 onto 0 to 1,
    // sampled with the vertices' uv. Its encoding is ColorEncoding::Linear.
    std::optional<std::size_t> normalImage;
    // Multiplies the normal image's x and y, tilting its normals further from the vertex normal,
    // or less far.
    float normalScale = 1.0F;
    AlphaMode alphaMode = AlphaMode::Opaque;
    // The coverage below which a cut-out material is not drawn, from 0 to 1. Used only by
    // AlphaMode::Cutout.
    float alphaCutoff = 0.5F;
    // Whether the surface is seen from behind as well as from its front.
    bool doubleSided = false;
};

// The luminance in nits that an emissive factor of 1 stands for. glTF gives the factor no unit,
// while the engine's light is in physical units
// (docs/adr/0026-physically-based-shading-in-physical-light-units.md); a few hundred nits is a lit
// screen or a backlit sign, what emissive parts of a model most often are. Against a sunny day's
// exposure it is faint, as a screen is in the sun.
inline constexpr float kEmissiveLuminance = 300.0F;

// A mesh placed relative to the model's origin.
struct Placement {
    // Index into Model::meshes.
    std::size_t mesh = 0;
    // Moves the mesh's local space into the model's.
    glm::mat4 transform{1.0F};
};

// Everything loaded from one model file (see "model" in CONTEXT.md), as plain CPU-side data. Every
// index one part holds into another is in range. A mesh may be placed more than once, or not at
// all. A file's image that materials use both as colour and as numbers is in images twice, once
// with each encoding.
struct Model {
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    std::vector<Image> images;
    std::vector<Placement> placements;
};

// Reads a glTF 2.0 model from a .gltf file, with its external buffers and images resolved relative
// to the file's folder, or from a .glb file. Each glTF primitive becomes one mesh, and the nodes of
// the default scene (or of the first, if none is the default) become placements. Missing normals
// become flat normals, missing texture coordinates (0, 0). Missing tangents are generated with
// MikkTSpace for a primitive whose material has a normal image, as glTF asks; any other primitive
// without them gets a tangent perpendicular to each normal. A file's tangents are ignored where its
// normals are missing, as glTF also asks. Of glTF's extensions, only
// KHR_materials_emissive_strength is read. What the engine cannot draw yet, such as points and
// lines, skins, cameras, other extensions and material properties other than the base colour,
// metallic, roughness, emission, occlusion and normals, is left out, and one warning lists all of
// it.
//
//   SourceMissing       the file does not exist
//   SourceUnreadable    the file exists but could not be read
//   InvalidModel        the file is not valid glTF; the reason is logged
//   InvalidGeometry     a primitive has no positions or an index out of range; the reason is logged
//   ResourceUnreadable  a buffer or image the model refers to is missing or could not be read
//   InvalidImage        an image a material uses is not a PNG or JPEG image, or is corrupt
[[nodiscard]] std::expected<Model, Error> loadModel(const std::filesystem::path& path);

} // namespace real::asset

#endif // REAL_ASSET_MODEL_HPP
