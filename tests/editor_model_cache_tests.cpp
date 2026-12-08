#include "real/asset/model.hpp"
#include "real/editor/error.hpp"
#include "real/editor/framing.hpp"
#include "real/editor/model_cache.hpp"
#include "real/render/renderer.hpp"
#include "real/scene/scene.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <system_error>
#include <vector>

// The cache is given a loader that needs no GPU: its models' meshes are left off the GPU, which
// the renderer would draw as nothing. Loading real models onto a GPU is checked by running the
// editor (README.md#running-the-editor).

using real::editor::Bounds;
using real::editor::CachedModel;
using real::editor::ModelCache;
using real::editor::modelCacheKey;

namespace {

constexpr double kTolerance = 1e-5;

void requireNear(const glm::vec3& actual, const glm::vec3& expected) {
    REQUIRE_THAT(static_cast<double>(actual.x),
                 Catch::Matchers::WithinAbs(static_cast<double>(expected.x), kTolerance));
    REQUIRE_THAT(static_cast<double>(actual.y),
                 Catch::Matchers::WithinAbs(static_cast<double>(expected.y), kTolerance));
    REQUIRE_THAT(static_cast<double>(actual.z),
                 Catch::Matchers::WithinAbs(static_cast<double>(expected.z), kTolerance));
}

// Where transform puts a point.
glm::vec3 place(const glm::mat4& transform, const glm::vec3& point) {
    return glm::vec3{transform * glm::vec4{point, 1.0F}};
}

// A model of one mesh, placed one metre along +X within the model, whose bounds are a one-metre
// cube around the model's origin.
CachedModel oneMeshModel() {
    CachedModel cached;
    cached.model.meshes.emplace_back();
    cached.model.materials.emplace_back();
    cached.model.placements.push_back(
        {.mesh = 0, .transform = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, 0.0F, 0.0F})});
    cached.gpu.meshes.emplace_back();
    cached.bounds = {.min = glm::vec3{-0.5F}, .max = glm::vec3{0.5F}};
    return cached;
}

// A loader that counts the loads it is asked for and gives oneMeshModel() for every path but
// missing.glb, which it reports missing.
struct CountingLoader {
    std::size_t* loads = nullptr;

    std::expected<CachedModel, real::editor::Error>
    operator()(const std::filesystem::path& path) const {
        ++*loads;
        if (path == "missing.glb") {
            return std::unexpected{real::editor::Error::ModelMissing};
        }
        return oneMeshModel();
    }
};

// A fresh directory under the system temporary directory, removed with its contents when the
// object is destroyed.
class TemporaryDirectory {
  public:
    TemporaryDirectory()
        : m_path(std::filesystem::temp_directory_path() /
                 ("real_model_cache_tests_" + std::to_string(std::random_device{}()))) {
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

// Makes path the working directory for as long as it lives, then restores the one before.
class WorkingDirectory {
  public:
    explicit WorkingDirectory(const std::filesystem::path& path)
        : m_previous(std::filesystem::current_path()) {
        std::filesystem::current_path(path);
    }

    WorkingDirectory(const WorkingDirectory&) = delete;
    WorkingDirectory& operator=(const WorkingDirectory&) = delete;
    WorkingDirectory(WorkingDirectory&&) = delete;
    WorkingDirectory& operator=(WorkingDirectory&&) = delete;

    ~WorkingDirectory() {
        std::error_code ignored;
        std::filesystem::current_path(m_previous, ignored);
    }

  private:
    std::filesystem::path m_previous;
};

// Creates an empty file at path.
void touch(const std::filesystem::path& path) {
    const std::ofstream file(path);
    REQUIRE(file.good());
}

} // namespace

TEST_CASE("a model cache key is absolute and normal", "[editor][model_cache]") {
    const TemporaryDirectory directory;
    std::filesystem::create_directories(directory.path() / "models");
    touch(directory.path() / "models" / "crate.glb");
    const WorkingDirectory working{directory.path()};

    const std::filesystem::path key = modelCacheKey("models/crate.glb");

    REQUIRE(key.is_absolute());
    REQUIRE(key == key.lexically_normal());
    REQUIRE(key.filename() == "crate.glb");
    REQUIRE(std::filesystem::equivalent(key, directory.path() / "models" / "crate.glb"));
}

TEST_CASE("every spelling of a file's path gives one model cache key", "[editor][model_cache]") {
    const TemporaryDirectory directory;
    std::filesystem::create_directories(directory.path() / "models");
    touch(directory.path() / "models" / "crate.glb");
    const WorkingDirectory working{directory.path()};

    const std::filesystem::path key = modelCacheKey(directory.path() / "models" / "crate.glb");

    REQUIRE(modelCacheKey("models/crate.glb") == key);
    REQUIRE(modelCacheKey("./models/crate.glb") == key);
    REQUIRE(modelCacheKey("models/../models/./crate.glb") == key);
    REQUIRE(modelCacheKey("models//crate.glb") == key);
#ifdef _WIN32
    // Windows' file systems ignore case, so these name the same file there.
    REQUIRE(modelCacheKey("MODELS/Crate.GLB") == key);
    REQUIRE(modelCacheKey("models\\crate.glb") == key);
#endif
}

TEST_CASE("a non-ASCII path gives one model cache key for every spelling",
          "[editor][model_cache]") {
    const TemporaryDirectory directory;
    // Polish names, with letters outside ASCII.
    const std::filesystem::path folder{u8"\u0141\u00F3d\u017A"};
    const std::filesystem::path file{u8"\u017C\u00F3\u0142w.glb"};
    std::filesystem::create_directories(directory.path() / folder);
    touch(directory.path() / folder / file);
    const WorkingDirectory working{directory.path()};

    const std::filesystem::path key = modelCacheKey(folder / file);

    REQUIRE(key.is_absolute());
    REQUIRE(key.filename() == file);
    REQUIRE(modelCacheKey(directory.path() / folder / "." / file) == key);
    REQUIRE(modelCacheKey(folder / ".." / folder / file) == key);
#ifdef _WIN32
    // The upper case of the same names, which the file system takes for the same file.
    REQUIRE(modelCacheKey(std::filesystem::path{u8"\u0141\u00D3D\u0179"} /
                          std::filesystem::path{u8"\u017B\u00D3\u0141W.GLB"}) == key);
#endif
}

TEST_CASE("a missing file's model cache key is still absolute and normal",
          "[editor][model_cache]") {
    const TemporaryDirectory directory;
    const WorkingDirectory working{directory.path()};

    const std::filesystem::path key = modelCacheKey("absent/../missing.glb");

    REQUIRE(key.is_absolute());
    REQUIRE(key == key.lexically_normal());
    REQUIRE(key == modelCacheKey("missing.glb"));
    REQUIRE(key.filename() == "missing.glb");
}

TEST_CASE("an empty path is its own model cache key", "[editor][model_cache]") {
    REQUIRE(modelCacheKey({}).empty());
}

TEST_CASE("the model cache loads a file once whatever its path's spelling",
          "[editor][model_cache]") {
    const TemporaryDirectory directory;
    touch(directory.path() / "crate.glb");
    const WorkingDirectory working{directory.path()};
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};

    const auto plain = cache.load("crate.glb");
    const auto dotted = cache.load("./crate.glb");
    const auto absolute = cache.load(directory.path() / "sub" / ".." / "crate.glb");

    REQUIRE(plain.has_value());
    REQUIRE(dotted.has_value());
    REQUIRE(absolute.has_value());
    REQUIRE(loads == 1);
    REQUIRE(&plain->get() == &dotted->get());
    REQUIRE(&plain->get() == &absolute->get());
    REQUIRE(cache.find("crate.glb") == &plain->get());
    REQUIRE(cache.find("./crate.glb") == &plain->get());
}

TEST_CASE("the model cache's find knows only spellings it has loaded", "[editor][model_cache]") {
    const TemporaryDirectory directory;
    touch(directory.path() / "crate.glb");
    const WorkingDirectory working{directory.path()};
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};

    REQUIRE(cache.load("crate.glb").has_value());

    REQUIRE(cache.find("./crate.glb") == nullptr);
}

TEST_CASE("the model cache loads a path once when two objects use it", "[editor][model_cache]") {
    real::scene::Scene scene;
    scene.add("Crate", "crate.glb", glm::mat4{1.0F});
    scene.add("Crate 2", "crate.glb", glm::translate(glm::mat4{1.0F}, glm::vec3{3.0F}));
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};

    std::vector<const CachedModel*> models;
    for (const real::scene::SceneObject& object : scene.objects()) {
        const auto model = cache.load(object.model);
        REQUIRE(model.has_value());
        models.push_back(&model->get());
    }

    REQUIRE(loads == 1);
    REQUIRE(models.at(0) == models.at(1));
    REQUIRE(cache.find("crate.glb") == models.at(0));
}

TEST_CASE("the model cache loads each path of its own", "[editor][model_cache]") {
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};

    const auto crate = cache.load("crate.glb");
    const auto barrel = cache.load("barrel.glb");

    REQUIRE(crate.has_value());
    REQUIRE(barrel.has_value());
    REQUIRE(loads == 2);
    REQUIRE(&crate->get() != &barrel->get());
}

TEST_CASE("the model cache keeps no model that failed to load", "[editor][model_cache]") {
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};

    const auto first = cache.load("missing.glb");
    const auto second = cache.load("missing.glb");

    REQUIRE(first.error() == real::editor::Error::ModelMissing);
    REQUIRE(second.error() == real::editor::Error::ModelMissing);
    REQUIRE(loads == 2);
    REQUIRE(cache.find("missing.glb") == nullptr);
}

TEST_CASE("the model cache's find never loads", "[editor][model_cache]") {
    std::size_t loads = 0;
    const ModelCache cache{CountingLoader{.loads = &loads}};

    REQUIRE(cache.find("crate.glb") == nullptr);
    REQUIRE(loads == 0);
}

TEST_CASE("a scene object's drawables are placed by its transform times the mesh's placement",
          "[editor][model_cache]") {
    real::scene::Scene scene;
    // A quarter turn about +Y turns +X towards -Z. Applied after the placement, it turns the mesh's
    // offset along +X to -Z; applied before, the mesh would stay on +X.
    const glm::mat4 turned = glm::rotate(glm::mat4{1.0F}, glm::radians(90.0F), glm::vec3{0, 1, 0});
    scene.add("Crate", "crate.glb", turned);
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};
    REQUIRE(cache.load("crate.glb").has_value());

    std::vector<real::render::Drawable> drawables;
    real::editor::sceneDrawables(scene, cache, real::scene::kNoObject, drawables);

    REQUIRE(drawables.size() == 1);
    requireNear(place(drawables.at(0).transform, glm::vec3{0.0F}), glm::vec3{0.0F, 0.0F, -1.0F});
}

TEST_CASE("only the selection's drawables are marked as selected", "[editor][model_cache]") {
    real::scene::Scene scene;
    scene.add("Crate", "crate.glb", glm::mat4{1.0F});
    const real::scene::ObjectId selected = scene.add("Crate 2", "crate.glb", glm::mat4{1.0F});
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};
    REQUIRE(cache.load("crate.glb").has_value());
    std::vector<real::render::Drawable> drawables;

    real::editor::sceneDrawables(scene, cache, selected, drawables);
    REQUIRE(drawables.size() == 2);
    REQUIRE_FALSE(drawables.at(0).selected);
    REQUIRE(drawables.at(1).selected);

    real::editor::sceneDrawables(scene, cache, real::scene::kNoObject, drawables);
    REQUIRE(drawables.size() == 2);
    REQUIRE_FALSE(drawables.at(0).selected);
    REQUIRE_FALSE(drawables.at(1).selected);
}

TEST_CASE("each object showing a model gets that model's drawables", "[editor][model_cache]") {
    real::scene::Scene scene;
    scene.add("Crate", "crate.glb", glm::mat4{1.0F});
    scene.add("Crate 2", "crate.glb", glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 2.0F, 0.0F}));
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};
    REQUIRE(cache.load("crate.glb").has_value());
    // What a previous frame left is replaced, not added to.
    std::vector<real::render::Drawable> drawables(3);

    real::editor::sceneDrawables(scene, cache, real::scene::kNoObject, drawables);

    REQUIRE(drawables.size() == 2);
    requireNear(place(drawables.at(0).transform, glm::vec3{0.0F}), glm::vec3{1.0F, 0.0F, 0.0F});
    requireNear(place(drawables.at(1).transform, glm::vec3{0.0F}), glm::vec3{1.0F, 2.0F, 0.0F});
    // Each carries its object's ID, so that picking it answers with the object.
    REQUIRE(drawables.at(0).objectId == static_cast<std::uint32_t>(scene.objects().front().id));
    REQUIRE(drawables.at(1).objectId == static_cast<std::uint32_t>(scene.objects().back().id));
}

TEST_CASE("an object whose model is not cached has no drawables", "[editor][model_cache]") {
    real::scene::Scene scene;
    scene.add("Ghost", "ghost.glb", glm::mat4{1.0F});
    std::size_t loads = 0;
    const ModelCache cache{CountingLoader{.loads = &loads}};

    std::vector<real::render::Drawable> drawables;
    real::editor::sceneDrawables(scene, cache, real::scene::kNoObject, drawables);

    REQUIRE(drawables.empty());
    REQUIRE_FALSE(real::editor::sceneBounds(scene, cache).has_value());
}

TEST_CASE("a scene's bounds hold every object's model where the object puts it",
          "[editor][model_cache]") {
    real::scene::Scene scene;
    scene.add("Crate", "crate.glb", glm::mat4{1.0F});
    scene.add("Crate 2", "crate.glb", glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 4.0F, 0.0F}));
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};
    REQUIRE(cache.load("crate.glb").has_value());

    const std::optional<Bounds> bounds = real::editor::sceneBounds(scene, cache);

    REQUIRE(bounds.has_value());
    // REQUIRE stops the test, but clang-tidy cannot see that, so the access is checked again.
    if (bounds) {
        requireNear(bounds->min, glm::vec3{-0.5F, -0.5F, -0.5F});
        requireNear(bounds->max, glm::vec3{0.5F, 4.5F, 0.5F});
    }
}

TEST_CASE("the model cache remembers why a path failed to load", "[editor][model_cache]") {
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};

    REQUIRE_FALSE(cache.load("missing.glb").has_value());
    REQUIRE(cache.load("crate.glb").has_value());

    REQUIRE(cache.failure("missing.glb") == real::editor::Error::ModelMissing);
    REQUIRE_FALSE(cache.failure("crate.glb").has_value());
    REQUIRE_FALSE(cache.failure("never-asked.glb").has_value());
}

TEST_CASE("a path that loads after failing has no failure", "[editor][model_cache]") {
    bool restored = false;
    ModelCache cache{[&restored](const std::filesystem::path&)
                         -> std::expected<CachedModel, real::editor::Error> {
        if (!restored) {
            return std::unexpected{real::editor::Error::ModelMissing};
        }
        return oneMeshModel();
    }};
    REQUIRE_FALSE(cache.load("crate.glb").has_value());

    restored = true;

    REQUIRE(cache.load("crate.glb").has_value());
    REQUIRE_FALSE(cache.failure("crate.glb").has_value());
    REQUIRE(cache.find("crate.glb") != nullptr);
}

TEST_CASE("loading a scene's models loads each path once and lists each failure once",
          "[editor][model_cache]") {
    real::scene::Scene scene;
    scene.add("Crate", "crate.glb", glm::mat4{1.0F});
    scene.add("Ghost", "missing.glb", glm::mat4{1.0F});
    scene.add("Ghost 2", "missing.glb", glm::mat4{1.0F});
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};

    const std::optional<std::string> message = real::editor::loadSceneModels(scene, cache);

    REQUIRE(loads == 2);
    REQUIRE(cache.find("crate.glb") != nullptr);
    REQUIRE(cache.failure("missing.glb") == real::editor::Error::ModelMissing);
    REQUIRE(message.has_value());
    if (message) {
        REQUIRE(message->contains("'missing.glb': model missing"));
        REQUIRE(message->find("missing.glb") == message->rfind("missing.glb"));
        REQUIRE_FALSE(message->contains("crate.glb"));
    }
}

TEST_CASE("loading a scene whose models all load gives no message", "[editor][model_cache]") {
    real::scene::Scene scene;
    scene.add("Crate", "crate.glb", glm::mat4{1.0F});
    std::size_t loads = 0;
    ModelCache cache{CountingLoader{.loads = &loads}};

    REQUIRE_FALSE(real::editor::loadSceneModels(scene, cache).has_value());
}
