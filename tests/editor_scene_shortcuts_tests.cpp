#include "real/editor/scene_shortcuts.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/key.hpp"

#include <catch2/catch_test_macros.hpp>

#include <initializer_list>

using real::editor::sceneShortcut;
using real::editor::SceneShortcut;
using real::platform::InputState;
using real::platform::Key;

namespace {

// A frame in which held were already held and pressed were pressed.
InputState keysInput(std::initializer_list<Key> held, std::initializer_list<Key> pressed) {
    InputState input;
    for (const Key key : held) {
        input.keyDown(key);
    }
    input.beginFrame();
    for (const Key key : pressed) {
        input.keyDown(key);
    }
    return input;
}

} // namespace

TEST_CASE("Delete, Ctrl+D, F and Ctrl+O are the scene's shortcuts", "[editor][scene_shortcuts]") {
    CHECK(sceneShortcut(keysInput({}, {Key::Delete}), true) == SceneShortcut::DeleteSelection);
    CHECK(sceneShortcut(keysInput({Key::LeftCtrl}, {Key::D}), true) ==
          SceneShortcut::DuplicateSelection);
    CHECK(sceneShortcut(keysInput({Key::RightCtrl}, {Key::D}), true) ==
          SceneShortcut::DuplicateSelection);
    CHECK(sceneShortcut(keysInput({}, {Key::F}), true) == SceneShortcut::FrameSelection);
    CHECK(sceneShortcut(keysInput({Key::LeftCtrl}, {Key::O}), true) == SceneShortcut::AddModel);
    CHECK(sceneShortcut(keysInput({Key::RightCtrl}, {Key::O}), true) == SceneShortcut::AddModel);
}

TEST_CASE("Ctrl must be held for O to add a model", "[editor][scene_shortcuts]") {
    CHECK(sceneShortcut(keysInput({}, {Key::O}), true) == SceneShortcut::None);
    CHECK(sceneShortcut(keysInput({Key::LeftCtrl}, {Key::O}), false) == SceneShortcut::None);
}

TEST_CASE("Ctrl must be held for D to duplicate and not for F to frame",
          "[editor][scene_shortcuts]") {
    CHECK(sceneShortcut(keysInput({}, {Key::D}), true) == SceneShortcut::None);
    CHECK(sceneShortcut(keysInput({Key::LeftCtrl}, {Key::F}), true) == SceneShortcut::None);
}

TEST_CASE("A key held from an earlier frame starts nothing", "[editor][scene_shortcuts]") {
    CHECK(sceneShortcut(keysInput({Key::Delete, Key::F}, {}), true) == SceneShortcut::None);
    CHECK(sceneShortcut(keysInput({Key::LeftCtrl, Key::D}, {}), true) == SceneShortcut::None);
}

TEST_CASE("No shortcut applies while shortcuts do not", "[editor][scene_shortcuts]") {
    CHECK(sceneShortcut(keysInput({}, {Key::Delete}), false) == SceneShortcut::None);
    CHECK(sceneShortcut(keysInput({Key::LeftCtrl}, {Key::D}), false) == SceneShortcut::None);
    CHECK(sceneShortcut(keysInput({}, {Key::F}), false) == SceneShortcut::None);
}

TEST_CASE("Deleting wins over duplicating, and duplicating over framing and adding a model",
          "[editor][scene_shortcuts]") {
    CHECK(sceneShortcut(keysInput({Key::LeftCtrl}, {Key::Delete, Key::D}), true) ==
          SceneShortcut::DeleteSelection);
    CHECK(sceneShortcut(keysInput({}, {Key::Delete, Key::F}), true) ==
          SceneShortcut::DeleteSelection);
    CHECK(sceneShortcut(keysInput({Key::LeftCtrl}, {Key::D, Key::O}), true) ==
          SceneShortcut::DuplicateSelection);
}
