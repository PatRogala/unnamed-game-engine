#include "real/asset/model.hpp"

#include "real/assert.hpp"
#include "real/io/file.hpp"
#include "real/io/utf8_path.hpp"
#include "real/log.hpp"

// fastgltf's headers instantiate std::exchange with a narrowing conversion, and MSVC reports the
// warning (C4242, which the build turns on) inside the standard library header, where marking
// fastgltf's own headers as external does not reach.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4242)
#endif
#include <fastgltf/core.hpp>
#include <fastgltf/glm_element_traits.hpp>
#include <fastgltf/tools.hpp>
#include <fastgltf/types.hpp>
#include <fastgltf/uri.hpp>
#ifdef _MSC_VER
#pragma warning(pop)
#endif
#include <glm/geometric.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <mikktspace.h>

namespace real::asset {
namespace {

constexpr std::size_t kMaxIndex = std::numeric_limits<std::uint32_t>::max();

// The glTF extensions loadModel() reads; noteIgnoredModelFeatures() lists the others a file uses.
constexpr fastgltf::Extensions kSupportedExtensions =
    fastgltf::Extensions::KHR_materials_emissive_strength;

// Everything loadModel() leaves out of a model, each named once, so that one warning lists it all.
class Omissions {
  public:
    void add(std::string_view what) {
        if (std::ranges::find(m_items, what) == m_items.end()) {
            m_items.emplace_back(what);
        }
    }

    void warn(const std::filesystem::path& path) const {
        if (m_items.empty()) {
            return;
        }
        std::string list;
        for (const std::string& item : m_items) {
            list += list.empty() ? item : ", " + item;
        }
        REAL_LOG_WARN(Asset, "{}: ignored what the engine cannot draw yet: {}", io::toUtf8(path),
                      list);
    }

  private:
    std::vector<std::string> m_items;
};

// A buffer view's bytes, or nothing if its buffer was not loaded or is shorter than the view says.
std::optional<std::span<const std::byte>> bufferViewBytes(const fastgltf::Asset& asset,
                                                          std::size_t viewIndex) {
    const fastgltf::BufferView& view = asset.bufferViews.at(viewIndex);
    const fastgltf::DataSource& source = asset.buffers.at(view.bufferIndex).data;

    std::span<const std::byte> buffer;
    if (const auto* const array = std::get_if<fastgltf::sources::Array>(&source)) {
        buffer = {array->bytes.data(), array->bytes.size_bytes()};
    } else if (const auto* const byteView = std::get_if<fastgltf::sources::ByteView>(&source)) {
        buffer = byteView->bytes;
    } else {
        // A remote URI: fastgltf loads only local files.
        return std::nullopt;
    }

    if (view.byteOffset > buffer.size() || view.byteLength > buffer.size() - view.byteOffset) {
        return std::nullopt;
    }
    return buffer.subspan(view.byteOffset, view.byteLength);
}

// Checks what fastgltf's accessor helpers read without checking: that the accessor has the
// expected type, and that all its elements lie within its buffer view's loaded bytes. An accessor
// without a buffer view reads as zeros and always fits.
std::expected<void, Error> checkAccessor(const fastgltf::Asset& asset,
                                         const fastgltf::Accessor& accessor,
                                         fastgltf::AccessorType expectedType) {
    if (accessor.type != expectedType) {
        REAL_LOG_ERROR(Asset, "an accessor's element type does not fit how it is used");
        return std::unexpected(Error::InvalidModel);
    }
    if (!accessor.bufferViewIndex.has_value() || accessor.count == 0) {
        return {};
    }

    const std::optional<std::span<const std::byte>> bytes =
        bufferViewBytes(asset, *accessor.bufferViewIndex);
    if (!bytes) {
        REAL_LOG_ERROR(Asset, "a buffer view lies outside its buffer, or its buffer is not loaded");
        return std::unexpected(Error::ResourceUnreadable);
    }

    const std::size_t elementSize =
        fastgltf::getElementByteSize(accessor.type, accessor.componentType);
    const std::size_t stride =
        asset.bufferViews.at(*accessor.bufferViewIndex).byteStride.value_or(elementSize);
    const std::size_t end = accessor.byteOffset + (stride * (accessor.count - 1)) + elementSize;
    if (end > bytes->size()) {
        REAL_LOG_ERROR(Asset, "an accessor reads {} bytes past the end of its buffer view",
                       end - bytes->size());
        return std::unexpected(Error::InvalidModel);
    }
    return {};
}

// The accessor of a primitive's attribute, or nullptr if the primitive does not have it.
std::expected<const fastgltf::Accessor*, Error> findAttribute(const fastgltf::Asset& asset,
                                                              const fastgltf::Primitive& primitive,
                                                              std::string_view name,
                                                              fastgltf::AccessorType expectedType) {
    const auto attribute = primitive.findAttribute(name);
    if (attribute == primitive.attributes.end()) {
        return nullptr;
    }
    const fastgltf::Accessor& accessor = asset.accessors.at(attribute->accessorIndex);
    return checkAccessor(asset, accessor, expectedType).transform([&] { return &accessor; });
}

void noteIgnoredAttributes(const fastgltf::Primitive& primitive, Omissions& omissions) {
    for (const fastgltf::Attribute& attribute : primitive.attributes) {
        const std::string_view name = attribute.name;
        if (name == "POSITION" || name == "NORMAL" || name == "TANGENT" || name == "TEXCOORD_0") {
            continue;
        }
        if (name.starts_with("TEXCOORD_")) {
            omissions.add("texture coordinate sets other than 0");
        } else {
            omissions.add("vertex attribute " + attribute.name);
        }
    }
    if (!primitive.targets.empty()) {
        omissions.add("morph targets");
    }
}

std::expected<std::vector<Vertex>, Error> readVertices(const fastgltf::Asset& asset,
                                                       const fastgltf::Primitive& primitive) {
    const auto positions =
        findAttribute(asset, primitive, "POSITION", fastgltf::AccessorType::Vec3);
    if (!positions) {
        return std::unexpected(positions.error());
    }
    if (*positions == nullptr) {
        REAL_LOG_ERROR(Asset, "a primitive has no positions");
        return std::unexpected(Error::InvalidGeometry);
    }
    const std::size_t count = (*positions)->count;
    if (count > kMaxIndex) {
        REAL_LOG_ERROR(Asset, "a primitive has {} vertices, more than 32-bit indices reach", count);
        return std::unexpected(Error::InvalidGeometry);
    }

    std::vector<Vertex> vertices(count);
    fastgltf::iterateAccessorWithIndex<glm::vec3>(
        asset, **positions,
        [&](glm::vec3 position, std::size_t index) { vertices.at(index).position = position; });

    const auto normals = findAttribute(asset, primitive, "NORMAL", fastgltf::AccessorType::Vec3);
    const auto uvs = findAttribute(asset, primitive, "TEXCOORD_0", fastgltf::AccessorType::Vec2);
    const auto tangents = findAttribute(asset, primitive, "TANGENT", fastgltf::AccessorType::Vec4);
    for (const auto& attribute : {normals, uvs, tangents}) {
        if (!attribute) {
            return std::unexpected(attribute.error());
        }
        if (*attribute != nullptr && (*attribute)->count != count) {
            REAL_LOG_ERROR(Asset, "a primitive's attributes have different numbers of elements");
            return std::unexpected(Error::InvalidModel);
        }
    }

    if (*normals != nullptr) {
        fastgltf::iterateAccessorWithIndex<glm::vec3>(
            asset, **normals,
            [&](glm::vec3 normal, std::size_t index) { vertices.at(index).normal = normal; });
    }
    if (*uvs != nullptr) {
        fastgltf::iterateAccessorWithIndex<glm::vec2>(
            asset, **uvs, [&](glm::vec2 uv, std::size_t index) { vertices.at(index).uv = uv; });
    }
    if (*tangents != nullptr) {
        fastgltf::iterateAccessorWithIndex<glm::vec4>(
            asset, **tangents, [&](glm::vec4 tangent, std::size_t index) {
                // glTF asks for exactly +1 or -1; a file that is a little off still says which.
                tangent.w = tangent.w < 0.0F ? -1.0F : 1.0F;
                vertices.at(index).tangent = tangent;
            });
    }
    return vertices;
}

// The primitive's indices as 32 bits, or 0, 1, 2, ... for a primitive without them.
std::expected<std::vector<std::uint32_t>, Error> readIndices(const fastgltf::Asset& asset,
                                                             const fastgltf::Primitive& primitive,
                                                             std::size_t vertexCount) {
    std::vector<std::uint32_t> indices;
    if (!primitive.indicesAccessor.has_value()) {
        indices.resize(vertexCount);
        std::ranges::iota(indices, std::uint32_t{0});
    } else {
        const fastgltf::Accessor& accessor = asset.accessors.at(*primitive.indicesAccessor);
        if (auto checked = checkAccessor(asset, accessor, fastgltf::AccessorType::Scalar);
            !checked) {
            return std::unexpected(checked.error());
        }
        indices.reserve(accessor.count);
        fastgltf::iterateAccessor<std::uint32_t>(
            asset, accessor, [&](std::uint32_t index) { indices.push_back(index); });
    }

    if (indices.size() % 3 != 0) {
        REAL_LOG_ERROR(Asset, "a triangle list has {} indices, which is not a multiple of three",
                       indices.size());
        return std::unexpected(Error::InvalidGeometry);
    }
    if (const auto outOfRange = std::ranges::find_if(
            indices, [&](std::uint32_t index) { return index >= vertexCount; });
        outOfRange != indices.end()) {
        REAL_LOG_ERROR(Asset, "index {} is out of range for a primitive with {} vertices",
                       *outOfRange, vertexCount);
        return std::unexpected(Error::InvalidGeometry);
    }
    return indices;
}

// Gives every triangle its own three vertices, all with the triangle's normal, as the glTF
// specification asks for a primitive without normals.
std::expected<Mesh, Error> withFlatNormals(const Mesh& mesh) {
    if (mesh.indices.size() > kMaxIndex) {
        REAL_LOG_ERROR(Asset,
                       "a primitive without normals has {} indices, more than 32-bit "
                       "indices reach once its vertices are unshared",
                       mesh.indices.size());
        return std::unexpected(Error::InvalidGeometry);
    }

    Mesh flat{.vertices = {}, .indices = {}, .material = mesh.material};
    flat.vertices.reserve(mesh.indices.size());
    flat.indices.reserve(mesh.indices.size());
    for (std::size_t first = 0; first < mesh.indices.size(); first += 3) {
        const std::array corners{mesh.vertices.at(mesh.indices.at(first)),
                                 mesh.vertices.at(mesh.indices.at(first + 1)),
                                 mesh.vertices.at(mesh.indices.at(first + 2))};
        const glm::vec3 perpendicular = glm::cross(corners.at(1).position - corners.at(0).position,
                                                   corners.at(2).position - corners.at(0).position);
        const float length = glm::length(perpendicular);
        // A triangle without area has no direction, and is never seen; any unit normal will do.
        const glm::vec3 normal =
            length > 0.0F ? perpendicular / length : glm::vec3(0.0F, 0.0F, 1.0F);
        for (Vertex corner : corners) {
            corner.normal = normal;
            flat.indices.push_back(static_cast<std::uint32_t>(flat.vertices.size()));
            flat.vertices.push_back(corner);
        }
    }
    return flat;
}

// A tangent perpendicular to the normal, with a bitangent sign of +1. Without a normal texture
// nothing depends on which way it points; +X is kept where it is perpendicular already.
glm::vec4 perpendicularTangent(glm::vec3 normal) {
    // The axis furthest from the normal of the two, so that what is left of it is never short.
    const glm::vec3 axis =
        std::abs(normal.x) < 0.9F ? glm::vec3{1.0F, 0.0F, 0.0F} : glm::vec3{0.0F, 1.0F, 0.0F};
    return {glm::normalize(axis - (normal * glm::dot(normal, axis))), 1.0F};
}

// What MikkTSpace reads a mesh through and writes its tangents to: one for each corner of each
// triangle, in the order of the mesh's indices.
struct TangentGeneration {
    const Mesh* mesh = nullptr;
    std::vector<glm::vec4> cornerTangents;
};

TangentGeneration& generationOf(const SMikkTSpaceContext* context) {
    return *static_cast<TangentGeneration*>(context->m_pUserData);
}

std::size_t cornerIndex(int face, int corner) {
    return (static_cast<std::size_t>(face) * 3) + static_cast<std::size_t>(corner);
}

const Vertex& vertexAt(const SMikkTSpaceContext* context, int face, int corner) {
    const Mesh& mesh = *generationOf(context).mesh;
    return mesh.vertices.at(mesh.indices.at(cornerIndex(face, corner)));
}

int faceCount(const SMikkTSpaceContext* context) {
    // generateTangents() has checked that the count fits.
    return static_cast<int>(generationOf(context).mesh->indices.size() / 3);
}

int cornersOfFace(const SMikkTSpaceContext* /*context*/, int /*face*/) {
    return 3;
}

void positionAt(const SMikkTSpaceContext* context, float* out, int face, int corner) {
    const glm::vec3& position = vertexAt(context, face, corner).position;
    std::ranges::copy(std::array{position.x, position.y, position.z}, out);
}

void normalAt(const SMikkTSpaceContext* context, float* out, int face, int corner) {
    const glm::vec3& normal = vertexAt(context, face, corner).normal;
    std::ranges::copy(std::array{normal.x, normal.y, normal.z}, out);
}

// MikkTSpace's bitangent follows its second texture coordinate. glTF's v runs down the image while
// a normal texture's +Y points up it, so v is flipped (docs/adr/0027-mikktspace-for-tangents.md).
void texCoordAt(const SMikkTSpaceContext* context, float* out, int face, int corner) {
    const glm::vec2& uv = vertexAt(context, face, corner).uv;
    std::ranges::copy(std::array{uv.x, 1.0F - uv.y}, out);
}

void setTangent(const SMikkTSpaceContext* context, const float* tangent, float sign, int face,
                int corner) {
    const glm::vec3 direction{tangent[0], tangent[1], tangent[2]};
    // MikkTSpace leaves the tangent zero where no triangle sharing the corner has area in both
    // space and texture space; any perpendicular one will do there.
    const glm::vec4 result =
        glm::dot(direction, direction) > 0.0F
            ? glm::vec4{direction, sign}
            : glm::vec4{glm::vec3{perpendicularTangent(vertexAt(context, face, corner).normal)},
                        sign};
    generationOf(context).cornerTangents.at(cornerIndex(face, corner)) = result;
}

// Gives the mesh MikkTSpace's tangents, as glTF asks for a primitive with a normal texture but no
// tangents. MikkTSpace gives each corner of each triangle its own; a vertex whose corners get
// different ones, as where mirrored UVs meet, is split into one copy for each, and vertices no
// triangle uses keep a perpendicular tangent.
std::expected<void, Error> generateTangents(Mesh& mesh) {
    for (Vertex& vertex : mesh.vertices) {
        vertex.tangent = perpendicularTangent(vertex.normal);
    }
    if (mesh.indices.empty()) {
        return {};
    }
    if (mesh.indices.size() / 3 > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        REAL_LOG_ERROR(Asset, "a primitive has {} triangles, more than MikkTSpace can take",
                       mesh.indices.size() / 3);
        return std::unexpected(Error::InvalidGeometry);
    }

    TangentGeneration generation{.mesh = &mesh,
                                 .cornerTangents = std::vector<glm::vec4>(mesh.indices.size())};
    SMikkTSpaceInterface callbacks{.m_getNumFaces = faceCount,
                                   .m_getNumVerticesOfFace = cornersOfFace,
                                   .m_getPosition = positionAt,
                                   .m_getNormal = normalAt,
                                   .m_getTexCoord = texCoordAt,
                                   .m_setTSpaceBasic = setTangent,
                                   .m_setTSpace = nullptr};
    const SMikkTSpaceContext context{.m_pInterface = &callbacks, .m_pUserData = &generation};
    // It fails only when it cannot allocate its working memory; the perpendicular tangents stay.
    if (genTangSpaceDefault(&context) == 0) {
        REAL_LOG_WARN(Asset, "MikkTSpace could not generate a primitive's tangents; its normal "
                             "texture will be lit wrongly");
        return {};
    }

    // For each vertex the file had, its copies so far, each with a different tangent.
    std::vector<std::vector<std::uint32_t>> copiesOf(mesh.vertices.size());
    for (std::size_t corner = 0; corner < mesh.indices.size(); ++corner) {
        const std::uint32_t original = mesh.indices.at(corner);
        const glm::vec4& tangent = generation.cornerTangents.at(corner);
        std::vector<std::uint32_t>& copies = copiesOf.at(original);
        if (const auto same = std::ranges::find_if(
                copies,
                [&](std::uint32_t copy) { return mesh.vertices.at(copy).tangent == tangent; });
            same != copies.end()) {
            mesh.indices.at(corner) = *same;
            continue;
        }
        if (copies.empty()) {
            mesh.vertices.at(original).tangent = tangent;
            copies.push_back(original);
            continue;
        }
        if (mesh.vertices.size() > kMaxIndex) {
            REAL_LOG_ERROR(Asset, "a primitive has more vertices than 32-bit indices reach once "
                                  "they are split where their tangents differ");
            return std::unexpected(Error::InvalidGeometry);
        }
        Vertex copy = mesh.vertices.at(original);
        copy.tangent = tangent;
        const auto index = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(copy);
        copies.push_back(index);
        mesh.indices.at(corner) = index;
    }
    return {};
}

// `needsTangents` says whether the primitive's material has a normal image, which is drawn wrongly
// with any tangents but the file's or MikkTSpace's.
std::expected<Mesh, Error> convertPrimitive(const fastgltf::Asset& asset,
                                            const fastgltf::Primitive& primitive,
                                            std::size_t material, bool needsTangents,
                                            Omissions& omissions) {
    noteIgnoredAttributes(primitive, omissions);

    auto vertices = readVertices(asset, primitive);
    if (!vertices) {
        return std::unexpected(vertices.error());
    }
    auto indices = readIndices(asset, primitive, vertices->size());
    if (!indices) {
        return std::unexpected(indices.error());
    }

    Mesh mesh{
        .vertices = std::move(*vertices), .indices = std::move(*indices), .material = material};
    const bool hasNormals = primitive.findAttribute("NORMAL") != primitive.attributes.end();
    // glTF asks that a file's tangents be ignored where its normals are missing.
    const bool hasTangents =
        hasNormals && primitive.findAttribute("TANGENT") != primitive.attributes.end();
    if (!hasNormals) {
        auto flat = withFlatNormals(mesh);
        if (!flat) {
            return std::unexpected(flat.error());
        }
        mesh = std::move(*flat);
    }
    if (hasTangents) {
        return mesh;
    }
    if (needsTangents) {
        return generateTangents(mesh).transform([&] { return std::move(mesh); });
    }
    for (Vertex& vertex : mesh.vertices) {
        vertex.tangent = perpendicularTangent(vertex.normal);
    }
    return mesh;
}

std::expected<Image, Error> readImageFile(const std::filesystem::path& directory,
                                          const fastgltf::sources::URI& source,
                                          ColorEncoding encoding) {
    if (!source.uri->isLocalPath()) {
        REAL_LOG_ERROR(Asset, "cannot read image {}: only local files are supported",
                       source.uri->string());
        return std::unexpected(Error::ResourceUnreadable);
    }
    // A URI writes characters outside ASCII, and spaces, as percent escapes of their UTF-8 bytes.
    // fastgltf's own fspath() decodes neither the escapes nor the UTF-8: it builds the path from a
    // char string, which Windows reads in the system's code page.
    const std::filesystem::path path =
        directory / io::pathFromUtf8(fastgltf::decodePercents(source.uri->path()));
    auto bytes = io::readFile(path);
    if (!bytes || source.fileByteOffset > bytes->size()) {
        REAL_LOG_ERROR(Asset, "cannot read image {}", io::toUtf8(path));
        return std::unexpected(Error::ResourceUnreadable);
    }
    return decodeImage(std::span<const std::byte>(*bytes).subspan(source.fileByteOffset), encoding);
}

std::expected<Image, Error> decodeGltfImage(const fastgltf::Asset& asset,
                                            const fastgltf::Image& image,
                                            const std::filesystem::path& directory,
                                            ColorEncoding encoding) {
    if (const auto* const view = std::get_if<fastgltf::sources::BufferView>(&image.data)) {
        const std::optional<std::span<const std::byte>> bytes =
            bufferViewBytes(asset, view->bufferViewIndex);
        if (!bytes) {
            REAL_LOG_ERROR(Asset, "an image's buffer view lies outside its buffer, or its "
                                  "buffer is not loaded");
            return std::unexpected(Error::ResourceUnreadable);
        }
        return decodeImage(*bytes, encoding);
    }
    if (const auto* const uri = std::get_if<fastgltf::sources::URI>(&image.data)) {
        return readImageFile(directory, *uri, encoding);
    }
    // A data URI, which fastgltf has already decoded.
    if (const auto* const array = std::get_if<fastgltf::sources::Array>(&image.data)) {
        return decodeImage({array->bytes.data(), array->bytes.size_bytes()}, encoding);
    }
    REAL_LOG_ERROR(Asset, "an image has no data fastgltf can provide");
    return std::unexpected(Error::InvalidModel);
}

AlphaMode alphaModeOf(fastgltf::AlphaMode mode) {
    switch (mode) {
    case fastgltf::AlphaMode::Opaque:
        return AlphaMode::Opaque;
    case fastgltf::AlphaMode::Mask:
        return AlphaMode::Cutout;
    case fastgltf::AlphaMode::Blend:
        return AlphaMode::Transparent;
    }
    REAL_UNREACHABLE();
}

// Decodes the model's images as materials use them, each once for each encoding it is used with.
class ImageDecoder {
  public:
    ImageDecoder(const fastgltf::Asset& asset, std::filesystem::path directory)
        : m_asset(&asset), m_directory(std::move(directory)), m_decoded(asset.images.size()) {}

    // The index in model.images of the image a material's texture uses, decoded with the given
    // encoding, or nothing if the engine cannot use the texture, which it notes in omissions.
    std::expected<std::optional<std::size_t>, Error>
    textureImage(const fastgltf::TextureInfo& textureInfo, ColorEncoding encoding, Model& model,
                 Omissions& omissions) {
        if (textureInfo.texCoordIndex != 0) {
            omissions.add("texture coordinate sets other than 0");
            return std::nullopt;
        }
        const fastgltf::Texture& texture = m_asset->textures.at(textureInfo.textureIndex);
        if (texture.samplerIndex.has_value()) {
            omissions.add("sampler settings");
        }
        if (!texture.imageIndex.has_value()) {
            omissions.add("images in formats other than PNG and JPEG");
            return std::nullopt;
        }

        std::optional<std::size_t>& slot =
            m_decoded.at(*texture.imageIndex).at(static_cast<std::size_t>(encoding));
        if (!slot) {
            auto image = decodeGltfImage(*m_asset, m_asset->images.at(*texture.imageIndex),
                                         m_directory, encoding);
            if (!image) {
                return std::unexpected(image.error());
            }
            slot = model.images.size();
            model.images.push_back(std::move(*image));
        }
        return slot;
    }

    // Sets image to what textureImage() gives for the texture in one of a material's slots, or
    // leaves it empty if the slot has none. Slots differ in what else they hold, and fastgltf
    // keeps some in an optional and some in a boxed_optional.
    template <typename Slot>
    std::expected<void, Error> slotImage(const Slot& slot, ColorEncoding encoding, Model& model,
                                         Omissions& omissions, std::optional<std::size_t>& image) {
        if (!slot.has_value()) {
            return {};
        }
        return textureImage(*slot, encoding, model, omissions)
            .transform([&](std::optional<std::size_t> index) { image = index; });
    }

  private:
    const fastgltf::Asset* m_asset;
    std::filesystem::path m_directory;
    // For each glTF image and each encoding, its index in model.images once it has been decoded
    // with that encoding.
    std::vector<std::array<std::optional<std::size_t>, 2>> m_decoded;
};

// Converts the model's materials, decoding the images their textures use. Images no material uses
// are never decoded.
std::expected<void, Error> convertMaterials(const fastgltf::Asset& asset,
                                            const std::filesystem::path& directory, Model& model,
                                            Omissions& omissions) {
    ImageDecoder decoder{asset, directory};
    for (const fastgltf::Material& gltfMaterial : asset.materials) {
        const fastgltf::PBRData& pbr = gltfMaterial.pbrData;
        const fastgltf::math::nvec4& factor = pbr.baseColorFactor;
        // glTF's emissive factor is a unitless colour: kEmissiveLuminance turns it into nits, and
        // KHR_materials_emissive_strength, 1 when the file does not use it, scales it beyond 1.
        const fastgltf::math::nvec3& emissive = gltfMaterial.emissiveFactor;
        Material& material = model.materials.emplace_back(
            Material{.baseColor = {factor.x(), factor.y(), factor.z(), factor.w()},
                     .baseColorImage = {},
                     .metallic = pbr.metallicFactor,
                     .roughness = pbr.roughnessFactor,
                     .metallicRoughnessImage = {},
                     .emissive = glm::vec3{emissive.x(), emissive.y(), emissive.z()} *
                                 kEmissiveLuminance * gltfMaterial.emissiveStrength,
                     .emissiveImage = {},
                     .occlusionImage = {},
                     .occlusionStrength = 1.0F,
                     .normalImage = {},
                     .normalScale = 1.0F,
                     .alphaMode = alphaModeOf(gltfMaterial.alphaMode),
                     // glTF allows any cutoff from 0 up; above 1 is held to 1, as the engine's
                     // materials take only 0 to 1.
                     .alphaCutoff = std::clamp(gltfMaterial.alphaCutoff, 0.0F, 1.0F),
                     .doubleSided = gltfMaterial.doubleSided});

        auto decoded =
            decoder
                .slotImage(pbr.baseColorTexture, ColorEncoding::Srgb, model, omissions,
                           material.baseColorImage)
                .and_then([&] {
                    return decoder.slotImage(pbr.metallicRoughnessTexture, ColorEncoding::Linear,
                                             model, omissions, material.metallicRoughnessImage);
                })
                .and_then([&] {
                    return decoder.slotImage(gltfMaterial.emissiveTexture, ColorEncoding::Srgb,
                                             model, omissions, material.emissiveImage);
                })
                .and_then([&] {
                    return decoder.slotImage(gltfMaterial.occlusionTexture, ColorEncoding::Linear,
                                             model, omissions, material.occlusionImage);
                })
                .and_then([&] {
                    return decoder.slotImage(gltfMaterial.normalTexture, ColorEncoding::Linear,
                                             model, omissions, material.normalImage);
                });
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (gltfMaterial.occlusionTexture.has_value()) {
            // glTF allows only 0 to 1; a file outside it is held to that range.
            material.occlusionStrength =
                std::clamp(gltfMaterial.occlusionTexture->strength, 0.0F, 1.0F);
        }
        if (gltfMaterial.normalTexture.has_value()) {
            material.normalScale = gltfMaterial.normalTexture->scale;
        }
    }
    return {};
}

// Converts every triangle-list primitive to a mesh. Returns, for each glTF mesh, the indices in
// model.meshes of the meshes its primitives became.
std::expected<std::vector<std::vector<std::size_t>>, Error>
convertMeshes(const fastgltf::Asset& asset, Model& model, Omissions& omissions) {
    // glTF's default material, for primitives that name none: white, and otherwise as a material
    // with no properties set. Added only if a primitive uses it.
    std::optional<std::size_t> defaultMaterial;

    std::vector<std::vector<std::size_t>> meshesOf(asset.meshes.size());
    for (std::size_t gltfMesh = 0; gltfMesh < asset.meshes.size(); ++gltfMesh) {
        for (const fastgltf::Primitive& primitive : asset.meshes.at(gltfMesh).primitives) {
            if (primitive.type != fastgltf::PrimitiveType::Triangles) {
                omissions.add("primitives that are not triangle lists");
                continue;
            }
            if (!primitive.materialIndex.has_value() && !defaultMaterial) {
                defaultMaterial = model.materials.size();
                model.materials.emplace_back();
            }
            const std::size_t material =
                primitive.materialIndex.has_value() ? *primitive.materialIndex : *defaultMaterial;
            const bool needsTangents = model.materials.at(material).normalImage.has_value();

            auto mesh = convertPrimitive(asset, primitive, material, needsTangents, omissions);
            if (!mesh) {
                return std::unexpected(mesh.error());
            }
            meshesOf.at(gltfMesh).push_back(model.meshes.size());
            model.meshes.push_back(std::move(*mesh));
        }
    }
    return meshesOf;
}

// Places the meshes of a node and its descendants. A node's transform applies on top of its
// parent's. `depth` counts the node's ancestors, to stop at a cycle that validation missed.
std::expected<void, Error> placeNode(const fastgltf::Asset& asset,
                                     const std::vector<std::vector<std::size_t>>& meshesOf,
                                     std::size_t nodeIndex, const glm::mat4& parent,
                                     std::size_t depth, Model& model) {
    if (depth >= asset.nodes.size()) {
        REAL_LOG_ERROR(Asset, "the node hierarchy has a cycle");
        return std::unexpected(Error::InvalidModel);
    }
    const fastgltf::Node& node = asset.nodes.at(nodeIndex);
    const glm::mat4 transform =
        parent * glm::make_mat4(fastgltf::getLocalTransformMatrix(node).data());

    if (node.meshIndex.has_value()) {
        for (const std::size_t mesh : meshesOf.at(*node.meshIndex)) {
            model.placements.push_back({.mesh = mesh, .transform = transform});
        }
    }
    for (const std::size_t child : node.children) {
        if (auto placed = placeNode(asset, meshesOf, child, transform, depth + 1, model); !placed) {
            return placed;
        }
    }
    return {};
}

void noteIgnoredModelFeatures(const fastgltf::Asset& asset, Omissions& omissions) {
    if (!asset.skins.empty()) {
        omissions.add("skins");
    }
    if (!asset.cameras.empty()) {
        omissions.add("cameras");
    }
    if (!asset.animations.empty()) {
        omissions.add("animations");
    }
    // The parser enables only kSupportedExtensions, so whatever another extension adds, such as
    // lights from KHR_lights_punctual, is not even read. A file that requires one fails to parse
    // instead.
    for (const std::string& extension : asset.extensionsUsed) {
        if (extension != fastgltf::extensions::KHR_materials_emissive_strength) {
            omissions.add("extension " + extension);
        }
    }
}

std::expected<fastgltf::Asset, Error> parse(const std::filesystem::path& path,
                                            std::span<const std::byte> bytes) {
    auto data = fastgltf::GltfDataBuffer::FromBytes(bytes.data(), bytes.size());
    if (data.error() != fastgltf::Error::None) {
        REAL_LOG_ERROR(Asset, "cannot load model {}: {}", io::toUtf8(path),
                       fastgltf::getErrorMessage(data.error()));
        return std::unexpected(Error::InvalidModel);
    }

    // External buffers are read by fastgltf; external images are not, so that only the images a
    // material uses are read, through real::io.
    std::filesystem::path directory = path.parent_path();
    if (directory.empty()) {
        directory = ".";
    }
    fastgltf::Parser parser{kSupportedExtensions};
    auto asset = parser.loadGltf(data.get(), directory, fastgltf::Options::LoadExternalBuffers);
    if (asset.error() == fastgltf::Error::None) {
        // Checks what parsing does not, such as indices of one part into another being in range.
        if (const fastgltf::Error invalid = fastgltf::validate(asset.get());
            invalid != fastgltf::Error::None) {
            REAL_LOG_ERROR(Asset, "{} is not valid glTF: {}", io::toUtf8(path),
                           fastgltf::getErrorMessage(invalid));
            return std::unexpected(Error::InvalidModel);
        }
        return std::move(asset.get());
    }

    REAL_LOG_ERROR(Asset, "cannot load model {}: {}", io::toUtf8(path),
                   fastgltf::getErrorMessage(asset.error()));
    return std::unexpected(asset.error() == fastgltf::Error::MissingExternalFile
                               ? Error::ResourceUnreadable
                               : Error::InvalidModel);
}

std::expected<Model, Error> convert(const std::filesystem::path& path,
                                    const fastgltf::Asset& asset) {
    Model model;
    Omissions omissions;
    noteIgnoredModelFeatures(asset, omissions);

    if (auto converted = convertMaterials(asset, path.parent_path(), model, omissions);
        !converted) {
        return std::unexpected(converted.error());
    }
    const auto meshesOf = convertMeshes(asset, model, omissions);
    if (!meshesOf) {
        return std::unexpected(meshesOf.error());
    }

    if (!asset.scenes.empty()) {
        const fastgltf::Scene& scene = asset.scenes.at(asset.defaultScene.value_or(0));
        for (const std::size_t root : scene.nodeIndices) {
            if (auto placed = placeNode(asset, *meshesOf, root, glm::mat4(1.0F), 0, model);
                !placed) {
                return std::unexpected(placed.error());
            }
        }
    }

    omissions.warn(path);
    return model;
}

} // namespace

std::expected<Model, Error> loadModel(const std::filesystem::path& path) {
    return io::readFile(path)
        .transform_error([](io::Error error) {
            return error == io::Error::NotFound ? Error::SourceMissing : Error::SourceUnreadable;
        })
        .and_then([&](const std::vector<std::byte>& bytes) { return parse(path, bytes); })
        .and_then([&](const fastgltf::Asset& asset) { return convert(path, asset); });
}

} // namespace real::asset
