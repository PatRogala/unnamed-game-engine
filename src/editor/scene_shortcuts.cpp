#include "real/editor/scene_shortcuts.hpp"

#include "real/platform/input_state.hpp"
#include "real/platform/key.hpp"

namespace real::editor {

SceneShortcut sceneShortcut(const platform::InputState& input, bool shortcutsApply) {
    using platform::Key;
    if (!shortcutsApply) {
        return SceneShortcut::None;
    }
    const bool ctrlHeld = input.isHeld(Key::LeftCtrl) || input.isHeld(Key::RightCtrl);
    if (input.wasPressed(Key::Delete)) {
        return SceneShortcut::DeleteSelection;
    }
    if (ctrlHeld && input.wasPressed(Key::D)) {
        return SceneShortcut::DuplicateSelection;
    }
    if (!ctrlHeld && input.wasPressed(Key::F)) {
        return SceneShortcut::FrameSelection;
    }
    if (!ctrlHeld) {
        return SceneShortcut::None;
    }
    if (input.wasPressed(Key::S)) {
        const bool shiftHeld = input.isHeld(Key::LeftShift) || input.isHeld(Key::RightShift);
        return shiftHeld ? SceneShortcut::SaveSceneAs : SceneShortcut::SaveScene;
    }
    if (input.wasPressed(Key::N)) {
        return SceneShortcut::NewScene;
    }
    if (input.wasPressed(Key::O)) {
        return SceneShortcut::OpenScene;
    }
    if (input.wasPressed(Key::I)) {
        return SceneShortcut::AddModel;
    }
    return SceneShortcut::None;
}

} // namespace real::editor
