#include "real/editor/scene_file_names.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <optional>

using real::editor::editorWindowTitle;
using real::editor::isSceneFile;
using real::editor::sceneName;
using real::editor::withSceneFileExtension;

TEST_CASE("A scene file is one whose name ends in .scene.json, in any case",
          "[editor][scene_file_names]") {
    CHECK(isSceneFile("level.scene.json"));
    CHECK(isSceneFile("scenes/Level.SCENE.Json"));
    CHECK(isSceneFile(".scene.json"));
    CHECK_FALSE(isSceneFile("level.json"));
    CHECK_FALSE(isSceneFile("level.scene"));
    CHECK_FALSE(isSceneFile("BoomBox.glb"));
    CHECK_FALSE(isSceneFile("level.scene.json/model.glb"));
    CHECK_FALSE(isSceneFile(""));
}

TEST_CASE("A name chosen to save a scene to is given .scene.json if it lacks it",
          "[editor][scene_file_names]") {
    using std::filesystem::path;
    CHECK(withSceneFileExtension("dir/level") == path{"dir/level.scene.json"});
    CHECK(withSceneFileExtension("dir/level.scene.json") == path{"dir/level.scene.json"});
    CHECK(withSceneFileExtension("level.Scene.JSON") == path{"level.Scene.JSON"});
    // Half of it is completed rather than repeated.
    CHECK(withSceneFileExtension("level.scene") == path{"level.scene.json"});
    CHECK(withSceneFileExtension("level.json") == path{"level.scene.json"});
    // Any other extension is part of the name.
    CHECK(withSceneFileExtension("level.v2") == path{"level.v2.scene.json"});
}

TEST_CASE("A scene is named by its file, or Untitled", "[editor][scene_file_names]") {
    CHECK(sceneName(std::nullopt) == "Untitled");
    CHECK(sceneName(std::filesystem::path{"C:/scenes/Level.scene.json"}) == "Level.scene.json");
}

TEST_CASE("The window's title names the scene, and ends in * while it has unsaved changes",
          "[editor][scene_file_names]") {
    CHECK(editorWindowTitle(std::nullopt, false) == "Untitled - real-engine editor");
    CHECK(editorWindowTitle(std::filesystem::path{"C:/scenes/Level.scene.json"}, false) ==
          "Level.scene.json - real-engine editor");
    CHECK(editorWindowTitle(std::nullopt, true) == "Untitled - real-engine editor*");
    CHECK(editorWindowTitle(std::filesystem::path{"C:/scenes/Level.scene.json"}, true) ==
          "Level.scene.json - real-engine editor*");
}
