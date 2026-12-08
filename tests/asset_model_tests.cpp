#include "real/asset/error.hpp"
#include "real/asset/model.hpp"
#include "real/log.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/vector_float2.hpp>
#include <glm/ext/vector_float3.hpp>
#include <glm/ext/vector_float4.hpp>
#include <glm/ext/vector_int2.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "captured_log.hpp"

// Encodes the test image of a model that shares one image between two textures. stb_image_write's
// implementation is compiled in asset_image_tests.cpp.
#include <stb_image_write.h>

namespace {

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;

const std::filesystem::path kAssets{REAL_ASSETS_DIR};

// A new empty directory in the system temporary directory, removed with everything in it when the
// object is destroyed.
class TemporaryDirectory {
  public:
    TemporaryDirectory()
        : m_path(std::filesystem::temp_directory_path() /
                 ("real_model_tests_" + std::to_string(std::random_device{}()))) {
        std::filesystem::create_directories(m_path);
    }

    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    TemporaryDirectory(TemporaryDirectory&&) = delete;
    TemporaryDirectory& operator=(TemporaryDirectory&&) = delete;

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(m_path, ignored);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return m_path;
    }

  private:
    std::filesystem::path m_path;
};

// The binary buffer of a test model, built up from values in the byte order glTF uses, which is
// the machine's on Windows.
class Buffer {
  public:
    void floats(std::initializer_list<float> values) {
        append(values);
    }

    void uint16s(std::initializer_list<std::uint16_t> values) {
        append(values);
    }

    void uint8s(std::initializer_list<std::uint8_t> values) {
        append(values);
    }

    [[nodiscard]] const std::vector<char>& bytes() const {
        return m_bytes;
    }

  private:
    template <typename T>
    void append(std::initializer_list<T> values) {
        for (const T value : values) {
            const std::size_t offset = m_bytes.size();
            m_bytes.resize(offset + sizeof(T));
            std::memcpy(&m_bytes.at(offset), &value, sizeof(T));
        }
    }

    std::vector<char> m_bytes;
};

void writeFile(const std::filesystem::path& path, std::string_view contents) {
    std::ofstream file(path, std::ios::binary);
    file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    REQUIRE(file.good());
}

// Writes `json` as model.gltf and `buffer` as model.bin next to it, and returns the .gltf's path.
std::filesystem::path writeModel(const TemporaryDirectory& directory, std::string_view json,
                                 const Buffer& buffer) {
    writeFile(directory.path() / "model.bin", {buffer.bytes().data(), buffer.bytes().size()});
    const std::filesystem::path path = directory.path() / "model.gltf";
    writeFile(path, json);
    return path;
}

// Corners of a triangle in the z = 0 plane, counterclockwise seen from +z. 36 bytes.
Buffer triangle() {
    Buffer buffer;
    buffer.floats({0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F});
    return buffer;
}

void checkUnitLength(const glm::vec3& normal) {
    CHECK_THAT(glm::length(normal), WithinAbs(1.0, 1e-5));
}

} // namespace

TEST_CASE("loadModel reads Box.glb", "[asset][model]") {
    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(kAssets / "Box.glb");
    REQUIRE(model.has_value());

    REQUIRE(model->meshes.size() == 1);
    const real::asset::Mesh& mesh = model->meshes.front();
    CHECK(mesh.vertices.size() == 24);
    CHECK(mesh.indices.size() == 36);
    for (const real::asset::Vertex& vertex : mesh.vertices) {
        checkUnitLength(vertex.normal);
    }

    REQUIRE(model->materials.size() == 1);
    CHECK(mesh.material == 0);
    const real::asset::Material& material = model->materials.front();
    CHECK_THAT(material.baseColor.x, WithinAbs(0.8, 1e-6));
    CHECK(material.baseColor.y == 0.0F);
    CHECK(material.baseColor.z == 0.0F);
    CHECK(material.baseColor.w == 1.0F);
    CHECK_FALSE(material.baseColorImage.has_value());
    // The file gives a metallic factor of 0 and no roughness factor, which defaults to 1.
    CHECK(material.metallic == 0.0F);
    CHECK(material.roughness == 1.0F);
    CHECK_FALSE(material.metallicRoughnessImage.has_value());
    CHECK(model->images.empty());

    // The root node's matrix turns the file's +Z up into +Y up; the mesh's own node adds nothing.
    REQUIRE(model->placements.size() == 1);
    const glm::mat4 rootMatrix{{1.0F, 0.0F, 0.0F, 0.0F},
                               {0.0F, 0.0F, -1.0F, 0.0F},
                               {0.0F, 1.0F, 0.0F, 0.0F},
                               {0.0F, 0.0F, 0.0F, 1.0F}};
    CHECK(model->placements.front().mesh == 0);
    CHECK(model->placements.front().transform == rootMatrix);
}

TEST_CASE("loadModel reads BoxTextured.glb with its image", "[asset][model]") {
    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(kAssets / "BoxTextured.glb");
    REQUIRE(model.has_value());

    REQUIRE(model->meshes.size() == 1);
    const real::asset::Mesh& mesh = model->meshes.front();
    CHECK(mesh.vertices.size() == 24);
    CHECK(mesh.indices.size() == 36);
    CHECK(std::ranges::any_of(mesh.vertices, [](const real::asset::Vertex& vertex) {
        return vertex.uv != glm::vec2(0.0F, 0.0F);
    }));

    REQUIRE(model->materials.size() == 1);
    const real::asset::Material& material = model->materials.front();
    CHECK(material.baseColor == glm::vec4(1.0F, 1.0F, 1.0F, 1.0F));
    CHECK(material.baseColorImage == std::size_t{0});

    REQUIRE(model->images.size() == 1);
    const real::asset::Image& image = model->images.front();
    CHECK(image.size == glm::ivec2(256, 256));
    CHECK(image.mips.size() == 9);
    CHECK(image.mips.back().size == glm::ivec2(1, 1));
}

namespace {

// The lowest and highest value one channel takes across an image's largest level.
std::pair<int, int> channelRange(const real::asset::Image& image, std::size_t channel) {
    int lowest = 255;
    int highest = 0;
    const std::vector<std::byte>& pixels = image.mips.front().pixels;
    for (std::size_t offset = channel; offset < pixels.size(); offset += 4) {
        const int value = std::to_integer<int>(pixels.at(offset));
        lowest = std::min(lowest, value);
        highest = std::max(highest, value);
    }
    return {lowest, highest};
}

} // namespace

TEST_CASE("loadModel reads MetalRoughSpheres.glb with its metallic-roughness image",
          "[asset][model]") {
    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(kAssets / "MetalRoughSpheres.glb");
    REQUIRE(model.has_value());

    // Metallic and roughness are read, so the warning no longer lists them.
    CHECK_THAT(log.text(), !ContainsSubstring("metallic"));

    REQUIRE(model->materials.size() == 1);
    const real::asset::Material& material = model->materials.front();
    CHECK(material.metallic == 1.0F);
    CHECK(material.roughness == 1.0F);
    REQUIRE(material.baseColorImage.has_value());
    REQUIRE(material.metallicRoughnessImage.has_value());
    CHECK(material.baseColorImage != material.metallicRoughnessImage);

    REQUIRE(model->images.size() == 2);
    const real::asset::Image& baseColor = model->images.at(*material.baseColorImage);
    const real::asset::Image& metallicRoughness =
        model->images.at(*material.metallicRoughnessImage);
    CHECK(baseColor.encoding == real::asset::ColorEncoding::Srgb);
    CHECK(metallicRoughness.encoding == real::asset::ColorEncoding::Linear);

    // The spheres run from smooth to rough one way and from dielectric to metal the other, so
    // both roughness, in green, and metallic, in blue, span nearly the whole range.
    for (const std::size_t channel : {std::size_t{1}, std::size_t{2}}) {
        const auto [lowest, highest] = channelRange(metallicRoughness, channel);
        CHECK(lowest < 32);
        CHECK(highest > 223);
    }
}

namespace {

void appendTo(void* context, void* data, int size) {
    auto& bytes = *static_cast<std::string*>(context);
    bytes.append(static_cast<const char*>(data), static_cast<std::size_t>(size));
}

} // namespace

TEST_CASE("loadModel decodes an image used as colour and as numbers once for each",
          "[asset][model]") {
    const TemporaryDirectory directory;
    // A 2x2 black and white checker: filtered as sRGB colour, its 1x1 level is the grey 188;
    // averaged as numbers, it is 128.
    constexpr std::array<std::uint8_t, 16> kChecker{
        0,   0,   0,   255, /**/ 255, 255, 255, 255, //
        255, 255, 255, 255, /**/ 0,   0,   0,   255,
    };
    std::string png;
    REQUIRE(stbi_write_png_to_func(appendTo, &png, 2, 2, 4, kChecker.data(), 2 * 4) != 0);
    writeFile(directory.path() / "checker.png", png);
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]}],
        "materials": [{"pbrMetallicRoughness": {
            "baseColorTexture": {"index": 0},
            "metallicFactor": 0.25,
            "roughnessFactor": 0.75,
            "metallicRoughnessTexture": {"index": 0}
        }}],
        "textures": [{"source": 0}],
        "images": [{"uri": "checker.png"}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "buffers": [{"uri": "model.bin", "byteLength": 36}]
    })",
                                 triangle());

    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(path);
    REQUIRE(model.has_value());
    CHECK(log.text().empty());

    REQUIRE(model->materials.size() == 1);
    const real::asset::Material& material = model->materials.front();
    CHECK(material.metallic == 0.25F);
    CHECK(material.roughness == 0.75F);
    REQUIRE(model->images.size() == 2);
    REQUIRE(material.baseColorImage.has_value());
    REQUIRE(material.metallicRoughnessImage.has_value());

    const real::asset::Image& colour = model->images.at(*material.baseColorImage);
    const real::asset::Image& numbers = model->images.at(*material.metallicRoughnessImage);
    CHECK(colour.encoding == real::asset::ColorEncoding::Srgb);
    CHECK(numbers.encoding == real::asset::ColorEncoding::Linear);
    REQUIRE(colour.mips.size() == 2);
    REQUIRE(numbers.mips.size() == 2);
    CHECK(std::abs(std::to_integer<int>(colour.mips.back().pixels.front()) - 188) <= 1);
    CHECK(std::abs(std::to_integer<int>(numbers.mips.back().pixels.front()) - 128) <= 1);
}

TEST_CASE("loadModel multiplies node transforms from the root down", "[asset][model]") {
    const TemporaryDirectory directory;
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"translation": [1, 0, 0], "children": [1]},
            {"scale": [2, 2, 2], "mesh": 0}
        ],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "buffers": [{"uri": "model.bin", "byteLength": 36}]
    })",
                                 triangle());

    const auto model = real::asset::loadModel(path);
    REQUIRE(model.has_value());
    REQUIRE(model->placements.size() == 1);

    // Scaled by the child first, then moved by the parent: (1, 0, 0) lands on (3, 0, 0).
    const glm::mat4 expected =
        glm::scale(glm::translate(glm::mat4(1.0F), glm::vec3(1.0F, 0.0F, 0.0F)), glm::vec3(2.0F));
    CHECK(model->placements.front().transform == expected);
    CHECK(model->placements.front().transform * glm::vec4(1.0F, 0.0F, 0.0F, 1.0F) ==
          glm::vec4(3.0F, 0.0F, 0.0F, 1.0F));
}

TEST_CASE("loadModel gives a primitive without normals flat normals", "[asset][model]") {
    // Two triangles sharing the edge from corner 0 to corner 1: one faces +z, the other +y.
    Buffer buffer;
    buffer.floats({0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F});
    buffer.uint16s({0, 1, 2, 0, 3, 1});

    const TemporaryDirectory directory;
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3",
             "min": [0, 0, 0], "max": [1, 1, 1]},
            {"bufferView": 1, "componentType": 5123, "count": 6, "type": "SCALAR"}
        ],
        "bufferViews": [
            {"buffer": 0, "byteLength": 48},
            {"buffer": 0, "byteOffset": 48, "byteLength": 12}
        ],
        "buffers": [{"uri": "model.bin", "byteLength": 60}]
    })",
                                 buffer);

    const auto model = real::asset::loadModel(path);
    REQUIRE(model.has_value());
    REQUIRE(model->meshes.size() == 1);
    const real::asset::Mesh& mesh = model->meshes.front();

    // Every triangle has its own corners, so the shared ones are no longer shared.
    REQUIRE(mesh.vertices.size() == 6);
    CHECK(mesh.indices == std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5});
    for (std::size_t corner = 0; corner < 3; ++corner) {
        CHECK(mesh.vertices.at(corner).normal == glm::vec3(0.0F, 0.0F, 1.0F));
        CHECK(mesh.vertices.at(corner + 3).normal == glm::vec3(0.0F, 1.0F, 0.0F));
    }
    CHECK(mesh.vertices.at(4).position == glm::vec3(0.0F, 0.0F, 1.0F));

    // Without texture coordinates every corner gets (0, 0); without a material, glTF's default.
    for (const real::asset::Vertex& vertex : mesh.vertices) {
        CHECK(vertex.uv == glm::vec2(0.0F, 0.0F));
    }
    REQUIRE(model->materials.size() == 1);
    CHECK(model->materials.front().baseColor == glm::vec4(1.0F));
    CHECK_FALSE(model->materials.front().baseColorImage.has_value());
}

TEST_CASE("loadModel widens 8-bit indices", "[asset][model]") {
    Buffer buffer = triangle();
    buffer.uint8s({2, 0, 1});

    const TemporaryDirectory directory;
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
             "min": [0, 0, 0], "max": [1, 1, 0]},
            {"bufferView": 1, "componentType": 5121, "count": 3, "type": "SCALAR"}
        ],
        "bufferViews": [
            {"buffer": 0, "byteLength": 36},
            {"buffer": 0, "byteOffset": 36, "byteLength": 3}
        ],
        "buffers": [{"uri": "model.bin", "byteLength": 39}]
    })",
                                 buffer);

    const auto model = real::asset::loadModel(path);
    REQUIRE(model.has_value());
    REQUIRE(model->meshes.size() == 1);
    // Flat normals unshare the corners in the order the indices name them.
    CHECK(model->meshes.front().vertices.at(0).position == glm::vec3(0.0F, 1.0F, 0.0F));
    // A model without scenes has nothing placed.
    CHECK(model->placements.empty());
}

TEST_CASE("loadModel skips a points primitive with one warning", "[asset][model]") {
    const TemporaryDirectory directory;
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "cameras": [{"type": "perspective", "perspective": {"yfov": 1.0, "znear": 0.1}}],
        "meshes": [{"primitives": [
            {"attributes": {"POSITION": 0}, "mode": 0},
            {"attributes": {"POSITION": 0}}
        ]}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "buffers": [{"uri": "model.bin", "byteLength": 36}]
    })",
                                 triangle());

    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(path);
    REQUIRE(model.has_value());

    CHECK(model->meshes.size() == 1);
    CHECK(model->placements.size() == 1);

    const std::string text = log.text();
    CHECK(std::ranges::count(text, '\n') == 1);
    CHECK_THAT(text, ContainsSubstring("asset|warning|"));
    CHECK_THAT(text, ContainsSubstring("primitives that are not triangle lists"));
    CHECK_THAT(text, ContainsSubstring("cameras"));
}

TEST_CASE("loadModel fails on an index out of range", "[asset][model]") {
    Buffer buffer = triangle();
    buffer.uint16s({0, 1, 3});

    const TemporaryDirectory directory;
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
             "min": [0, 0, 0], "max": [1, 1, 0]},
            {"bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR"}
        ],
        "bufferViews": [
            {"buffer": 0, "byteLength": 36},
            {"buffer": 0, "byteOffset": 36, "byteLength": 6}
        ],
        "buffers": [{"uri": "model.bin", "byteLength": 42}]
    })",
                                 buffer);

    const real::tests::CapturedLog log(real::log::Category::Asset);
    CHECK(real::asset::loadModel(path).error() == real::asset::Error::InvalidGeometry);
}

TEST_CASE("loadModel fails on a primitive without positions", "[asset][model]") {
    const TemporaryDirectory directory;
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "meshes": [{"primitives": [{"attributes": {"NORMAL": 0}}]}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "buffers": [{"uri": "model.bin", "byteLength": 36}]
    })",
                                 triangle());

    const real::tests::CapturedLog log(real::log::Category::Asset);
    CHECK(real::asset::loadModel(path).error() == real::asset::Error::InvalidGeometry);
}

TEST_CASE("loadModel fails when a buffer file is missing", "[asset][model]") {
    const TemporaryDirectory directory;
    const auto path = directory.path() / "model.gltf";
    writeFile(path, R"({
        "asset": {"version": "2.0"},
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "buffers": [{"uri": "missing.bin", "byteLength": 36}]
    })");

    const real::tests::CapturedLog log(real::log::Category::Asset);
    CHECK(real::asset::loadModel(path).error() == real::asset::Error::ResourceUnreadable);
}

TEST_CASE("loadModel fails on a file that is not glTF", "[asset][model]") {
    const TemporaryDirectory directory;
    const auto path = directory.path() / "model.gltf";
    writeFile(path, "not glTF at all");

    const real::tests::CapturedLog log(real::log::Category::Asset);
    CHECK(real::asset::loadModel(path).error() == real::asset::Error::InvalidModel);
}

TEST_CASE("loadModel reports a missing file as a missing source", "[asset][model]") {
    const TemporaryDirectory directory;
    CHECK(real::asset::loadModel(directory.path() / "nothing.glb").error() ==
          real::asset::Error::SourceMissing);
}

TEST_CASE("loadModel reads emission in nits and occlusion with its strength", "[asset][model]") {
    const TemporaryDirectory directory;
    constexpr std::array<std::uint8_t, 4> kTexel{200, 100, 50, 255};
    std::string png;
    REQUIRE(stbi_write_png_to_func(appendTo, &png, 1, 1, 4, kTexel.data(), 4) != 0);
    writeFile(directory.path() / "texel.png", png);
    // One image is both the emissive colour and the occlusion, as ORM-packed files share theirs.
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "extensionsUsed": ["KHR_materials_emissive_strength"],
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]}],
        "materials": [
            {
                "emissiveFactor": [1, 0.5, 0.25],
                "emissiveTexture": {"index": 0},
                "occlusionTexture": {"index": 0, "strength": 0.5},
                "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 4}}
            },
            {"emissiveFactor": [0.5, 0.5, 0.5]}
        ],
        "textures": [{"source": 0}],
        "images": [{"uri": "texel.png"}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "buffers": [{"uri": "model.bin", "byteLength": 36}]
    })",
                                 triangle());

    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(path);
    REQUIRE(model.has_value());
    // Emission, occlusion and the extension are read, so nothing is left out.
    CHECK(log.text().empty());

    REQUIRE(model->materials.size() == 2);
    const real::asset::Material& strong = model->materials.at(0);
    const glm::vec3 expected =
        glm::vec3{1.0F, 0.5F, 0.25F} * real::asset::kEmissiveLuminance * 4.0F;
    CHECK(strong.emissive == expected);
    CHECK(strong.occlusionStrength == 0.5F);
    REQUIRE(strong.emissiveImage.has_value());
    REQUIRE(strong.occlusionImage.has_value());
    CHECK(model->images.at(*strong.emissiveImage).encoding == real::asset::ColorEncoding::Srgb);
    CHECK(model->images.at(*strong.occlusionImage).encoding == real::asset::ColorEncoding::Linear);

    // Without the extension, the factor is scaled by kEmissiveLuminance alone, and a material
    // without textures has none, with glTF's default strength.
    const real::asset::Material& plain = model->materials.at(1);
    CHECK(plain.emissive == glm::vec3{0.5F * real::asset::kEmissiveLuminance});
    CHECK_FALSE(plain.emissiveImage.has_value());
    CHECK_FALSE(plain.occlusionImage.has_value());
    CHECK(plain.occlusionStrength == 1.0F);
}

TEST_CASE("loadModel reads BoomBox.glb's emission and its occlusion packed with metallic-roughness",
          "[asset][model]") {
    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(kAssets / "BoomBox.glb");
    REQUIRE(model.has_value());

    // Its emission, occlusion and normal texture are all read.
    CHECK_THAT(log.text(), !ContainsSubstring("normal"));
    CHECK_THAT(log.text(), !ContainsSubstring("emission"));
    CHECK_THAT(log.text(), !ContainsSubstring("occlusion"));

    REQUIRE(model->materials.size() == 1);
    const real::asset::Material& material = model->materials.front();
    // An emissive factor of 1, whose texture says where the dials glow.
    CHECK(material.emissive == glm::vec3{real::asset::kEmissiveLuminance});
    REQUIRE(material.emissiveImage.has_value());
    CHECK(model->images.at(*material.emissiveImage).encoding == real::asset::ColorEncoding::Srgb);
    // Occlusion in red, roughness in green and metallic in blue, all in one image, decoded once.
    CHECK(material.occlusionImage == material.metallicRoughnessImage);
    CHECK(material.occlusionStrength == 1.0F);
    REQUIRE(material.normalImage.has_value());
    CHECK(model->images.at(*material.normalImage).encoding == real::asset::ColorEncoding::Linear);
    REQUIRE(model->images.size() == 4);
}

TEST_CASE("loadModel reads AlphaBlendModeTest.glb's alpha modes and cutoffs", "[asset][model]") {
    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(kAssets / "AlphaBlendModeTest.glb");
    REQUIRE(model.has_value());
    CHECK_THAT(log.text(), !ContainsSubstring("alpha"));
    CHECK_THAT(log.text(), !ContainsSubstring("double-sided"));

    using real::asset::AlphaMode;
    // In the file's order: the bed, then blended, cut at 0.25, at 0.75, at the default, opaque.
    REQUIRE(model->materials.size() == 6);
    const auto& materials = model->materials;
    CHECK(materials.at(0).alphaMode == AlphaMode::Opaque);
    CHECK(materials.at(1).alphaMode == AlphaMode::Transparent);
    CHECK(materials.at(2).alphaMode == AlphaMode::Cutout);
    CHECK(materials.at(2).alphaCutoff == 0.25F);
    CHECK(materials.at(3).alphaMode == AlphaMode::Cutout);
    CHECK(materials.at(3).alphaCutoff == 0.75F);
    CHECK(materials.at(4).alphaMode == AlphaMode::Cutout);
    CHECK(materials.at(4).alphaCutoff == 0.5F);
    CHECK(materials.at(5).alphaMode == AlphaMode::Opaque);
}

TEST_CASE("loadModel reads CompareAlphaCoverage.glb's cut-out and blended fur with its texture",
          "[asset][model]") {
    const auto model = real::asset::loadModel(kAssets / "CompareAlphaCoverage.glb");
    REQUIRE(model.has_value());

    using real::asset::AlphaMode;
    // In the file's order: opaque fur, the floor, cut-out fur and blended fur, whose coverage is
    // in their base colour texture's alpha.
    REQUIRE(model->materials.size() == 4);
    const real::asset::Material& cutout = model->materials.at(2);
    CHECK(cutout.alphaMode == AlphaMode::Cutout);
    CHECK(cutout.alphaCutoff == 0.2F);
    CHECK(cutout.baseColorImage.has_value());
    const real::asset::Material& blended = model->materials.at(3);
    CHECK(blended.alphaMode == AlphaMode::Transparent);
    CHECK(blended.baseColorImage.has_value());
}

TEST_CASE("loadModel reads double-sided materials, and defaults to opaque and single-sided",
          "[asset][model]") {
    const TemporaryDirectory directory;
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [
            {"attributes": {"POSITION": 0}, "material": 0},
            {"attributes": {"POSITION": 0}, "material": 1}
        ]}],
        "materials": [{"doubleSided": true}, {}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "buffers": [{"uri": "model.bin", "byteLength": 36}]
    })",
                                 triangle());

    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(path);
    REQUIRE(model.has_value());
    CHECK(log.text().empty());

    REQUIRE(model->materials.size() == 2);
    CHECK(model->materials.at(0).doubleSided);
    const real::asset::Material& plain = model->materials.at(1);
    CHECK(plain.alphaMode == real::asset::AlphaMode::Opaque);
    CHECK(plain.alphaCutoff == 0.5F);
    CHECK_FALSE(plain.doubleSided);
}

TEST_CASE("loadModel holds an alpha cutoff above 1 to 1", "[asset][model]") {
    const TemporaryDirectory directory;
    const auto path = writeModel(directory, R"({
        "asset": {"version": "2.0"},
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]}],
        "materials": [{"alphaMode": "MASK", "alphaCutoff": 1.5}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "buffers": [{"uri": "model.bin", "byteLength": 36}]
    })",
                                 triangle());

    const auto model = real::asset::loadModel(path);
    REQUIRE(model.has_value());
    REQUIRE(model->materials.size() == 1);
    CHECK(model->materials.front().alphaCutoff == 1.0F);
}

namespace {

// A mesh facing +Z to write as a test model: its corners' positions and texture coordinates, and,
// if the file is to have them, their tangents.
struct FlatMesh {
    std::vector<glm::vec3> positions;
    std::vector<glm::vec2> uvs;
    std::vector<std::uint16_t> indices;
    std::vector<glm::vec4> tangents;
};

template <typename T>
void appendBytes(std::string& bytes, const std::vector<T>& values) {
    if (values.empty()) {
        return;
    }
    const std::size_t offset = bytes.size();
    bytes.resize(offset + (values.size() * sizeof(T)));
    std::memcpy(&bytes.at(offset), values.data(), values.size() * sizeof(T));
}

// Writes the mesh as model.gltf in the directory, every normal +Z, with one material whose normal
// texture, if it has one, is a 1x1 image with the given scale. Returns the .gltf's path.
std::filesystem::path writeFlatMesh(const TemporaryDirectory& directory, const FlatMesh& mesh,
                                    bool normalTexture, float normalScale = 1.0F) {
    std::string png;
    constexpr std::array<std::uint8_t, 4> kFlat{128, 128, 255, 255};
    REQUIRE(stbi_write_png_to_func(appendTo, &png, 1, 1, 4, kFlat.data(), 4) != 0);
    writeFile(directory.path() / "normal.png", png);

    const std::vector<glm::vec3> normals(mesh.positions.size(), glm::vec3{0.0F, 0.0F, 1.0F});
    std::string bytes;
    appendBytes(bytes, mesh.positions);
    appendBytes(bytes, normals);
    appendBytes(bytes, mesh.uvs);
    appendBytes(bytes, mesh.indices);
    appendBytes(bytes, mesh.tangents);
    writeFile(directory.path() / "model.bin", bytes);

    const std::size_t count = mesh.positions.size();
    const std::size_t uvOffset = count * 24;
    const std::size_t indexOffset = uvOffset + (count * 8);
    const std::size_t tangentOffset = indexOffset + (mesh.indices.size() * 2);
    const bool hasTangents = !mesh.tangents.empty();
    const std::string material =
        normalTexture
            ? std::format(R"({{"normalTexture": {{"index": 0, "scale": {}}}}})", normalScale)
            : "{}";
    const std::string json = std::format(
        R"({{
        "asset": {{"version": "2.0"}},
        "scenes": [{{"nodes": [0]}}],
        "nodes": [{{"mesh": 0}}],
        "meshes": [{{"primitives": [{{
            "attributes": {{"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2{}}},
            "indices": 3, "material": 0}}]}}],
        "materials": [{}],
        "textures": [{{"source": 0}}],
        "images": [{{"uri": "normal.png"}}],
        "accessors": [
            {{"bufferView": 0, "componentType": 5126, "count": {}, "type": "VEC3",
              "min": [-10, -10, -10], "max": [10, 10, 10]}},
            {{"bufferView": 1, "componentType": 5126, "count": {}, "type": "VEC3"}},
            {{"bufferView": 2, "componentType": 5126, "count": {}, "type": "VEC2"}},
            {{"bufferView": 3, "componentType": 5123, "count": {}, "type": "SCALAR"}}{}
        ],
        "bufferViews": [
            {{"buffer": 0, "byteOffset": 0, "byteLength": {}}},
            {{"buffer": 0, "byteOffset": {}, "byteLength": {}}},
            {{"buffer": 0, "byteOffset": {}, "byteLength": {}}},
            {{"buffer": 0, "byteOffset": {}, "byteLength": {}}}{}
        ],
        "buffers": [{{"uri": "model.bin", "byteLength": {}}}]
    }})",
        hasTangents ? R"(, "TANGENT": 4)" : "", material, count, count, count, mesh.indices.size(),
        hasTangents ? std::format(R"(,
            {{"bufferView": 4, "componentType": 5126, "count": {}, "type": "VEC4"}})",
                                  mesh.tangents.size())
                    : "",
        count * 12, count * 12, count * 12, uvOffset, count * 8, indexOffset,
        mesh.indices.size() * 2,
        hasTangents ? std::format(R"(,
            {{"buffer": 0, "byteOffset": {}, "byteLength": {}}})",
                                  tangentOffset, mesh.tangents.size() * 16)
                    : "",
        bytes.size());
    const std::filesystem::path path = directory.path() / "model.gltf";
    writeFile(path, json);
    return path;
}

// A square one unit across facing +Z, with the image's top left on its top left corner, as glTF
// lays images out: u runs along +X, v down, along -Y.
FlatMesh texturedSquare() {
    return {.positions = {{0.0F, 0.0F, 0.0F},
                          {1.0F, 0.0F, 0.0F},
                          {1.0F, 1.0F, 0.0F},
                          {0.0F, 1.0F, 0.0F}},
            .uvs = {{0.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 0.0F}, {0.0F, 0.0F}},
            .indices = {0, 1, 2, 0, 2, 3},
            .tangents = {}};
}

// Whether the tangent is close to the given direction and has the given bitangent sign.
bool tangentIs(const glm::vec4& tangent, glm::vec3 direction, float sign) {
    return glm::length(glm::vec3{tangent} - direction) < 1e-4F && tangent.w == sign;
}

} // namespace

TEST_CASE("loadModel generates tangents along +U for a primitive with a normal texture",
          "[asset][model][tangent]") {
    const TemporaryDirectory directory;
    const auto path = writeFlatMesh(directory, texturedSquare(), true, 0.5F);

    const real::tests::CapturedLog log(real::log::Category::Asset);
    const auto model = real::asset::loadModel(path);
    REQUIRE(model.has_value());
    CHECK(log.text().empty());

    REQUIRE(model->materials.size() == 1);
    const real::asset::Material& material = model->materials.front();
    REQUIRE(material.normalImage.has_value());
    CHECK(model->images.at(*material.normalImage).encoding == real::asset::ColorEncoding::Linear);
    CHECK(material.normalScale == 0.5F);

    REQUIRE(model->meshes.size() == 1);
    const real::asset::Mesh& mesh = model->meshes.front();
    // Every corner agrees, so none is split.
    CHECK(mesh.vertices.size() == 4);
    for (const real::asset::Vertex& vertex : mesh.vertices) {
        // Along +U, which is +X, and perpendicular to the normal.
        CHECK(tangentIs(vertex.tangent, {1.0F, 0.0F, 0.0F}, 1.0F));
        CHECK_THAT(glm::dot(glm::vec3{vertex.tangent}, vertex.normal), WithinAbs(0.0, 1e-6));
        // The bitangent points up the image, towards decreasing v, which is +Y.
        const glm::vec3 bitangent =
            glm::cross(vertex.normal, glm::vec3{vertex.tangent}) * vertex.tangent.w;
        CHECK(glm::length(bitangent - glm::vec3{0.0F, 1.0F, 0.0F}) < 1e-4F);
    }
}

TEST_CASE("loadModel splits the vertices where mirrored texture coordinates meet",
          "[asset][model][tangent]") {
    // Two squares side by side along X, sharing the edge at x = 0. The image is mirrored about
    // that edge: u runs along +X on the right and along -X on the left, as when a model's two
    // halves share one half of a texture.
    const FlatMesh strip{
        .positions = {{-1.0F, 0.0F, 0.0F},
                      {0.0F, 0.0F, 0.0F},
                      {1.0F, 0.0F, 0.0F},
                      {-1.0F, 1.0F, 0.0F},
                      {0.0F, 1.0F, 0.0F},
                      {1.0F, 1.0F, 0.0F}},
        .uvs = {{1.0F, 1.0F}, {0.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 0.0F}, {0.0F, 0.0F}, {1.0F, 0.0F}},
        .indices = {0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4},
        .tangents = {}};
    const TemporaryDirectory directory;
    const auto model = real::asset::loadModel(writeFlatMesh(directory, strip, true));
    REQUIRE(model.has_value());

    REQUIRE(model->meshes.size() == 1);
    const real::asset::Mesh& mesh = model->meshes.front();
    // The two corners on the shared edge are each split in two.
    CHECK(mesh.vertices.size() == 8);
    REQUIRE(mesh.indices.size() == 12);
    for (std::size_t corner = 0; corner < mesh.indices.size(); ++corner) {
        const real::asset::Vertex& vertex = mesh.vertices.at(mesh.indices.at(corner));
        const bool left = corner < 6;
        CAPTURE(corner);
        // Along +U either way, and both bitangents point up the image, +Y, so on the left, where
        // +U is -X, the sign is -1.
        CHECK(tangentIs(vertex.tangent, {left ? -1.0F : 1.0F, 0.0F, 0.0F}, left ? -1.0F : 1.0F));
    }
    // Splitting kept each corner where it was.
    CHECK(mesh.vertices.at(mesh.indices.at(1)).position == glm::vec3{0.0F, 0.0F, 0.0F});
    CHECK(mesh.vertices.at(mesh.indices.at(6)).position == glm::vec3{0.0F, 0.0F, 0.0F});
    CHECK(mesh.indices.at(1) != mesh.indices.at(6));
}

TEST_CASE("loadModel keeps a file's tangents", "[asset][model][tangent]") {
    FlatMesh square = texturedSquare();
    // Not what MikkTSpace would give, so that keeping them shows.
    square.tangents.assign(4, glm::vec4{0.0F, 1.0F, 0.0F, -0.9F});
    const TemporaryDirectory directory;
    const auto model = real::asset::loadModel(writeFlatMesh(directory, square, true));
    REQUIRE(model.has_value());

    REQUIRE(model->meshes.size() == 1);
    const real::asset::Mesh& mesh = model->meshes.front();
    CHECK(mesh.vertices.size() == 4);
    for (const real::asset::Vertex& vertex : mesh.vertices) {
        // A sign that is a little off is read as the sign it is closest to.
        CHECK(vertex.tangent == glm::vec4{0.0F, 1.0F, 0.0F, -1.0F});
    }
}

TEST_CASE("loadModel gives a primitive without a normal texture tangents perpendicular to its "
          "normals",
          "[asset][model][tangent]") {
    const auto model = real::asset::loadModel(kAssets / "Box.glb");
    REQUIRE(model.has_value());

    REQUIRE(model->meshes.size() == 1);
    for (const real::asset::Vertex& vertex : model->meshes.front().vertices) {
        CHECK_THAT(glm::length(glm::vec3{vertex.tangent}), WithinAbs(1.0, 1e-5));
        CHECK_THAT(glm::dot(glm::vec3{vertex.tangent}, vertex.normal), WithinAbs(0.0, 1e-5));
        CHECK(std::abs(vertex.tangent.w) == 1.0F);
    }
}

TEST_CASE("loadModel keeps NormalTangentMirrorTest.glb's own tangents", "[asset][model][tangent]") {
    const auto model = real::asset::loadModel(kAssets / "NormalTangentMirrorTest.glb");
    REQUIRE(model.has_value());

    REQUIRE(model->meshes.size() == 1);
    const real::asset::Mesh& mesh = model->meshes.front();
    // As many vertices as the file has: its tangents are used, so none is split.
    CHECK(mesh.vertices.size() == 2770);
    REQUIRE(model->materials.at(mesh.material).normalImage.has_value());
    // Its spheres' halves are mirrored, so both bitangent signs appear.
    CHECK(std::ranges::any_of(
        mesh.vertices, [](const real::asset::Vertex& vertex) { return vertex.tangent.w == 1.0F; }));
    CHECK(std::ranges::any_of(mesh.vertices, [](const real::asset::Vertex& vertex) {
        return vertex.tangent.w == -1.0F;
    }));
}

TEST_CASE("loadModel generates NormalTangentTest.glb's tangents with MikkTSpace",
          "[asset][model][tangent]") {
    const auto model = real::asset::loadModel(kAssets / "NormalTangentTest.glb");
    REQUIRE(model.has_value());

    REQUIRE(model->meshes.size() == 1);
    const real::asset::Mesh& mesh = model->meshes.front();
    REQUIRE(model->materials.at(mesh.material).normalImage.has_value());
    // At least the file's vertices, and more where MikkTSpace splits them.
    CHECK(mesh.vertices.size() >= 3983);
    CHECK(mesh.indices.size() == 23322);
    for (const real::asset::Vertex& vertex : mesh.vertices) {
        CHECK_THAT(glm::length(glm::vec3{vertex.tangent}), WithinAbs(1.0, 1e-4));
        CHECK_THAT(glm::dot(glm::vec3{vertex.tangent}, vertex.normal), WithinAbs(0.0, 1e-4));
        CHECK(std::abs(vertex.tangent.w) == 1.0F);
    }
}

namespace {

// "ŁЖ日": Polish, Cyrillic and Japanese letters, which no one Windows code page holds together, so
// converting it to the system's code page fails whatever the system's language.
const std::filesystem::path kNonAsciiStem{u8"ŁЖ日"};
constexpr std::string_view kNonAsciiStemUtf8{"\xC5\x81\xD0\x96\xE6\x97\xA5"};

// The file name kNonAsciiStem with extension, such as ".png".
std::filesystem::path nonAsciiFile(std::string_view extension) {
    std::filesystem::path name = kNonAsciiStem;
    name += extension;
    return name;
}

} // namespace

TEST_CASE("loadModel reads a model and an image named in letters outside ASCII", "[asset][model]") {
    const TemporaryDirectory directory;
    constexpr std::array<std::uint8_t, 4> kTexel{200, 100, 50, 255};
    std::string png;
    REQUIRE(stbi_write_png_to_func(appendTo, &png, 1, 1, 4, kTexel.data(), 4) != 0);
    writeFile(directory.path() / nonAsciiFile(".png"), png);
    writeFile(directory.path() / "model.bin",
              {triangle().bytes().data(), triangle().bytes().size()});
    const std::filesystem::path path = directory.path() / nonAsciiFile(".gltf");
    // A URI writes the image's UTF-8 name with percent escapes.
    writeFile(path, R"({
        "asset": {"version": "2.0"},
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]}],
        "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
        "textures": [{"source": 0}],
        "images": [{"uri": "%C5%81%D0%96%E6%97%A5.png"}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "buffers": [{"uri": "model.bin", "byteLength": 36}]
    })");

    const auto model = real::asset::loadModel(path);

    REQUIRE(model.has_value());
    REQUIRE(model->images.size() == 1);
    CHECK(model->images.front().size == glm::ivec2{1, 1});
}

TEST_CASE("loadModel logs a model's name outside ASCII as UTF-8", "[asset][model]") {
    const TemporaryDirectory directory;
    const std::filesystem::path path = directory.path() / nonAsciiFile(".gltf");
    writeFile(path, "not glTF at all");
    const real::tests::CapturedLog log(real::log::Category::Asset);

    CHECK(real::asset::loadModel(path).error() == real::asset::Error::InvalidModel);
    CHECK_THAT(log.text(), ContainsSubstring(std::string{kNonAsciiStemUtf8} + ".gltf"));
}
