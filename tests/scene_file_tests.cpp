#include "real/io/utf8_path.hpp"
#include "real/scene/error.hpp"
#include "real/scene/lighting.hpp"
#include "real/scene/scene.hpp"
#include "real/scene/scene_file.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <iterator>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

using real::scene::ErrorCode;
using real::scene::ObjectId;
using real::scene::Scene;
using real::scene::SceneObject;

namespace {

// A fresh directory under the system temporary directory, removed with its contents when the
// object is destroyed.
class TemporaryDirectory {
  public:
    TemporaryDirectory()
        : m_path(std::filesystem::temp_directory_path() /
                 ("real_scene_file_tests_" + std::to_string(std::random_device{}()))) {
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

std::string readText(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void writeText(const std::filesystem::path& path, std::string_view text) {
    std::ofstream file(path, std::ios::binary);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
}

// text with its one occurrence of from replaced by to; fails the test if from is not there once.
std::string replaced(std::string text, std::string_view from, std::string_view to) {
    const std::size_t at = text.find(from);
    REQUIRE(at != std::string::npos);
    REQUIRE(text.find(from, at + 1) == std::string::npos);
    return text.replace(at, from.size(), to);
}

std::array<std::uint32_t, 16> bitsOf(const glm::mat4& matrix) {
    return std::bit_cast<std::array<std::uint32_t, 16>>(matrix);
}

// A transform whose floats have no short decimal form, so that only a bit-exact round trip keeps
// them, along with the extremes of float.
glm::mat4 awkwardTransform() {
    glm::mat4 transform = glm::rotate(glm::translate(glm::mat4{1.0F}, {0.1F, -2.3F, 1e-7F}),
                                      glm::radians(33.3F), glm::vec3{1.0F, 2.0F, 3.0F});
    transform[0][3] = -0.0F;
    transform[1][3] = std::numeric_limits<float>::max();
    transform[2][3] = std::numeric_limits<float>::denorm_min();
    return transform;
}

real::scene::Lighting unusualLighting() {
    real::scene::Lighting lighting;
    lighting.light = {
        .elevation = 0.123F, .azimuth = 4.56F, .color = {1.0F, 0.9F, 0.8F}, .illuminance = 12.5F};
    lighting.ambient.skyColor = {0.1F, 0.2F, 0.3F};
    lighting.ambient.groundLuminance = 7.0F;
    lighting.environment = {.panorama = "sunset.hdr",
                            .yaw = -1.25F,
                            .shown = false,
                            .illuminance = 3'000.0F,
                            .luminanceCeiling = 2.5F};
    lighting.ev100 = 9.5F;
    return lighting;
}

// The text of a valid file holding one object named "Crate", for the refusal tests to break.
std::string validFileText(const std::filesystem::path& folder) {
    Scene scene;
    scene.add("Crate", folder / "crate.glb", glm::mat4{1.0F});
    const std::filesystem::path path = folder / "valid.scene.json";
    REQUIRE(real::scene::save(scene, path));
    return readText(path);
}

// Loading text, written to a file in folder, fails with code and a detail that contains each of
// the given parts.
void requireRefused(const std::filesystem::path& folder, std::string_view text, ErrorCode code,
                    std::initializer_list<std::string_view> detailParts) {
    const std::filesystem::path path = folder / "broken.scene.json";
    writeText(path, text);
    const auto loaded = real::scene::load(path);
    REQUIRE_FALSE(loaded);
    CHECK(loaded.error().code == code);
    for (const std::string_view part : detailParts) {
        CHECK(loaded.error().detail.contains(part));
    }
}

} // namespace

TEST_CASE("A saved scene loads as it was saved", "[scene][scene_file]") {
    const TemporaryDirectory directory;
    Scene scene;
    const ObjectId crate = scene.add("Crate", directory.path() / "crate.glb", awkwardTransform());
    const ObjectId lamp =
        scene.add("Lamp", directory.path() / "models" / "lamp.glb", glm::mat4{2.0F});
    // Deleted last, so that the last ID is above every saved object's.
    const ObjectId deleted = scene.add("Gone", directory.path() / "gone.glb", glm::mat4{1.0F});
    REQUIRE(scene.remove(deleted));
    scene.lighting() = unusualLighting();

    const std::filesystem::path path = directory.path() / "room.scene.json";
    REQUIRE(real::scene::save(scene, path));
    auto loaded = real::scene::load(path);
    REQUIRE(loaded);

    REQUIRE(loaded->objects().size() == 2);
    const SceneObject& loadedCrate = loaded->objects().front();
    const SceneObject& loadedLamp = loaded->objects().back();
    CHECK(loadedCrate.id == crate);
    CHECK(loadedCrate.name == "Crate");
    CHECK(loadedCrate.model == directory.path() / "crate.glb");
    CHECK(bitsOf(loadedCrate.transform) == bitsOf(awkwardTransform()));
    CHECK(loadedLamp.id == lamp);
    CHECK(loadedLamp.name == "Lamp");
    CHECK(loadedLamp.model == directory.path() / "models" / "lamp.glb");
    CHECK(bitsOf(loadedLamp.transform) == bitsOf(glm::mat4{2.0F}));
    CHECK(loaded->lastId() == deleted);
    CHECK(loaded->lighting() == unusualLighting());

    SECTION("and hands out IDs after the saved last ID") {
        CHECK(std::to_underlying(loaded->add("New", "new.glb", glm::mat4{1.0F})) ==
              std::to_underlying(deleted) + 1);
    }
}

TEST_CASE("An empty scene with no environment round-trips", "[scene][scene_file]") {
    const TemporaryDirectory directory;
    const Scene scene;
    const std::filesystem::path path = directory.path() / "empty.scene.json";
    REQUIRE(real::scene::save(scene, path));

    const auto loaded = real::scene::load(path);
    REQUIRE(loaded);
    CHECK(loaded->objects().empty());
    CHECK(loaded->lastId() == real::scene::kNoObject);
    CHECK_FALSE(loaded->lighting().environment.panorama.has_value());
    CHECK(loaded->lighting() == scene.lighting());
    CHECK(readText(path).contains(R"("panorama": null)"));
}

TEST_CASE("A scene file is indented JSON that starts with its version", "[scene][scene_file]") {
    const TemporaryDirectory directory;
    const std::string text = validFileText(directory.path());
    CHECK(text.starts_with("{\n    \"version\": 1,\n    \"lastId\": 1,\n    \"objects\": [\n"));
    CHECK(text.ends_with("}\n"));
}

TEST_CASE("Model paths are written relative to the scene file's folder", "[scene][scene_file]") {
    const TemporaryDirectory directory;
    const std::filesystem::path folder = directory.path() / "scenes";
    std::filesystem::create_directories(folder);
    Scene scene;
    scene.add("Inside", folder / "models" / "crate.glb", glm::mat4{1.0F});
    scene.add("Beside", directory.path() / "lamp.glb", glm::mat4{1.0F});

    const std::filesystem::path path = folder / "room.scene.json";
    REQUIRE(real::scene::save(scene, path));

    const std::string text = readText(path);
    CHECK(text.contains(R"("model": "models/crate.glb")"));
    CHECK(text.contains(R"("model": "../lamp.glb")"));

    SECTION("and resolved against it when loaded, wherever the folder has moved") {
        const std::filesystem::path moved = directory.path() / "moved";
        std::filesystem::rename(folder, moved);
        const auto loaded = real::scene::load(moved / "room.scene.json");
        REQUIRE(loaded);
        CHECK(loaded->objects().front().model == moved / "models" / "crate.glb");
        CHECK(loaded->objects().back().model == directory.path() / "lamp.glb");
    }
}

TEST_CASE("A model path on another drive is written absolute", "[scene][scene_file]") {
    const TemporaryDirectory directory;
    const bool tempOnQ = real::io::toUtf8(directory.path().root_name()) == "Q:";
    const std::string otherDrive = tempOnQ ? "R:" : "Q:";
    Scene scene;
    scene.add("Far", std::filesystem::path(otherDrive + "\\models\\far.glb"), glm::mat4{1.0F});

    const std::filesystem::path path = directory.path() / "far.scene.json";
    REQUIRE(real::scene::save(scene, path));
    CHECK(readText(path).contains(R"("model": ")" + otherDrive + R"(/models/far.glb")"));

    const auto loaded = real::scene::load(path);
    REQUIRE(loaded);
    CHECK(loaded->objects().front().model ==
          std::filesystem::path(otherDrive + "\\models\\far.glb"));
}

TEST_CASE("Names and paths outside ASCII round-trip as UTF-8", "[scene][scene_file]") {
    const TemporaryDirectory directory;
    const std::filesystem::path folder = directory.path() / real::io::pathFromUtf8("Zażółć 場面");
    std::filesystem::create_directories(folder);
    const std::filesystem::path model = folder / real::io::pathFromUtf8("modele/łódź ☃.glb");
    Scene scene;
    scene.add("Krzesło ☃", model, glm::mat4{1.0F});

    const std::filesystem::path path = folder / real::io::pathFromUtf8("pokój.scene.json");
    REQUIRE(real::scene::save(scene, path));
    CHECK(readText(path).contains(R"("model": "modele/łódź ☃.glb")"));

    const auto loaded = real::scene::load(path);
    REQUIRE(loaded);
    CHECK(loaded->objects().front().name == "Krzesło ☃");
    CHECK(loaded->objects().front().model == model.lexically_normal());
}

TEST_CASE("A file that is not there or cannot be written is reported", "[scene][scene_file]") {
    const TemporaryDirectory directory;

    const auto loaded = real::scene::load(directory.path() / "missing.scene.json");
    REQUIRE_FALSE(loaded);
    CHECK(loaded.error().code == ErrorCode::FileNotFound);

    const auto saved = real::scene::save(Scene{}, directory.path() / "no folder" / "a.scene.json");
    REQUIRE_FALSE(saved);
    CHECK(saved.error().code == ErrorCode::FileUnwritable);
}

TEST_CASE("Loading refuses a file it cannot trust, saying what and where", "[scene][scene_file]") {
    const TemporaryDirectory directory;
    const std::string valid = validFileText(directory.path());

    SECTION("a newer version") {
        requireRefused(directory.path(), R"({"version": 2, "something": "else"})",
                       ErrorCode::NewerVersion, {"version 2"});
    }
    SECTION("malformed JSON") {
        requireRefused(directory.path(), replaced(valid, R"("lastId": 1,)", R"("lastId": 1,,)"),
                       ErrorCode::InvalidJson, {"line 3"});
    }
    SECTION("an empty file") {
        requireRefused(directory.path(), "", ErrorCode::InvalidJson, {});
    }
    SECTION("JSON that is not an object") {
        requireRefused(directory.path(), "[1, 2]", ErrorCode::InvalidValue, {"the file"});
    }
    SECTION("a missing version") {
        requireRefused(directory.path(), replaced(valid, R"("version": 1,)", ""),
                       ErrorCode::MissingField, {"the file", R"("version")"});
    }
    SECTION("a missing field of an object") {
        requireRefused(directory.path(), replaced(valid, R"("name": "Crate",)", ""),
                       ErrorCode::MissingField, {"objects[0]", R"("name")"});
    }
    SECTION("a missing field of the lighting") {
        requireRefused(directory.path(), replaced(valid, R"("ev100": 15.0)", R"("other": 15.0)"),
                       ErrorCode::MissingField, {"lighting", R"("ev100")"});
    }
    SECTION("a name that is not a string") {
        requireRefused(directory.path(), replaced(valid, R"("name": "Crate")", R"("name": 5)"),
                       ErrorCode::InvalidValue, {"objects[0].name", "a string"});
    }
    SECTION("an ID that is not a whole number") {
        requireRefused(directory.path(), replaced(valid, R"("id": 1,)", R"("id": 1.5,)"),
                       ErrorCode::InvalidValue, {"objects[0].id"});
    }
    SECTION("an ID of 0, which no object has") {
        requireRefused(directory.path(), replaced(valid, R"("id": 1,)", R"("id": 0,)"),
                       ErrorCode::InvalidValue, {"objects[0].id"});
    }
    SECTION("a negative last ID") {
        requireRefused(directory.path(), replaced(valid, R"("lastId": 1,)", R"("lastId": -1,)"),
                       ErrorCode::InvalidValue, {"lastId"});
    }
    SECTION("a transform of the wrong length") {
        requireRefused(directory.path(),
                       replaced(valid, R"("transform": [)", R"("transform": [1.0,)"),
                       ErrorCode::InvalidValue, {"objects[0].transform", "16 numbers"});
    }
    SECTION("a colour that is not numbers") {
        requireRefused(directory.path(),
                       replaced(valid, R"("skyColor": [)", R"("skyColor": ["blue",)"),
                       ErrorCode::InvalidValue, {"lighting.ambient.skyColor"});
    }
    SECTION("a panorama that is neither a name nor null") {
        requireRefused(directory.path(),
                       replaced(valid, R"("panorama": null)", R"("panorama": false)"),
                       ErrorCode::InvalidValue, {"lighting.environment.panorama"});
    }
    SECTION("duplicate IDs") {
        Scene scene;
        scene.add("A", "a.glb", glm::mat4{1.0F});
        scene.add("B", "b.glb", glm::mat4{1.0F});
        const std::filesystem::path path = directory.path() / "two.scene.json";
        REQUIRE(real::scene::save(scene, path));
        requireRefused(directory.path(), replaced(readText(path), R"("id": 2,)", R"("id": 1,)"),
                       ErrorCode::DuplicateId, {"objects[0]", "objects[1]", "ID 1"});
    }
    SECTION("an ID above the last ID") {
        requireRefused(directory.path(), replaced(valid, R"("id": 1,)", R"("id": 2,)"),
                       ErrorCode::IdAboveLastId, {"objects[0]", "ID 2", "lastId 1"});
    }
}

TEST_CASE("Every error code has a description", "[scene][scene_file]") {
    CHECK(real::scene::toString(ErrorCode::FileNotFound) == "file not found");
    CHECK(real::scene::toString(ErrorCode::IdAboveLastId) == "id above last id");
}
