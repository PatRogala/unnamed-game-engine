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
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "captured_log.hpp"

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
