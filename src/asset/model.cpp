#include "real/asset/model.hpp"

#include "real/assert.hpp"
#include "real/io/file.hpp"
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
#ifdef _MSC_VER
#pragma warning(pop)
#endif
#include <glm/geometric.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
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
        REAL_LOG_WARN(Asset, "{}: ignored what the engine cannot draw yet: {}", path.string(),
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
        if (name == "POSITION" || name == "NORMAL" || name == "TEXCOORD_0") {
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
    for (const auto& attribute : {normals, uvs}) {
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

std::expected<Mesh, Error> convertPrimitive(const fastgltf::Asset& asset,
                                            const fastgltf::Primitive& primitive,
                                            std::size_t material, Omissions& omissions) {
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
    if (primitive.findAttribute("NORMAL") == primitive.attributes.end()) {
        return withFlatNormals(mesh);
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
    const std::filesystem::path path = directory / source.uri->fspath();
    auto bytes = io::readFile(path);
    if (!bytes || source.fileByteOffset > bytes->size()) {
        REAL_LOG_ERROR(Asset, "cannot read image {}", path.string());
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

void noteIgnoredMaterialProperties(const fastgltf::Material& material, Omissions& omissions) {
    if (material.normalTexture.has_value()) {
        omissions.add("normal textures");
    }
    if (material.alphaMode != fastgltf::AlphaMode::Opaque) {
        omissions.add("alpha modes other than opaque");
    }
    if (material.doubleSided) {
        omissions.add("double-sided materials");
    }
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
        noteIgnoredMaterialProperties(gltfMaterial, omissions);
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
                     .occlusionStrength = 1.0F});

        if (pbr.baseColorTexture.has_value()) {
            auto image =
                decoder.textureImage(*pbr.baseColorTexture, ColorEncoding::Srgb, model, omissions);
            if (!image) {
                return std::unexpected(image.error());
            }
            material.baseColorImage = *image;
        }
        if (pbr.metallicRoughnessTexture.has_value()) {
            auto image = decoder.textureImage(*pbr.metallicRoughnessTexture, ColorEncoding::Linear,
                                              model, omissions);
            if (!image) {
                return std::unexpected(image.error());
            }
            material.metallicRoughnessImage = *image;
        }

        if (gltfMaterial.emissiveTexture.has_value()) {
            auto image = decoder.textureImage(*gltfMaterial.emissiveTexture, ColorEncoding::Srgb,
                                              model, omissions);
            if (!image) {
                return std::unexpected(image.error());
            }
            material.emissiveImage = *image;
        }
        if (gltfMaterial.occlusionTexture.has_value()) {
            auto image = decoder.textureImage(*gltfMaterial.occlusionTexture, ColorEncoding::Linear,
                                              model, omissions);
            if (!image) {
                return std::unexpected(image.error());
            }
            material.occlusionImage = *image;
            // glTF allows only 0 to 1; a file outside it is held to that range.
            material.occlusionStrength =
                std::clamp(gltfMaterial.occlusionTexture->strength, 0.0F, 1.0F);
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

            auto mesh = convertPrimitive(asset, primitive, material, omissions);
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
        REAL_LOG_ERROR(Asset, "cannot load model {}: {}", path.string(),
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
            REAL_LOG_ERROR(Asset, "{} is not valid glTF: {}", path.string(),
                           fastgltf::getErrorMessage(invalid));
            return std::unexpected(Error::InvalidModel);
        }
        return std::move(asset.get());
    }

    REAL_LOG_ERROR(Asset, "cannot load model {}: {}", path.string(),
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
