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
    if (ctrlHeld && input.wasPressed(Key::O)) {
        return SceneShortcut::AddModel;
    }
    return SceneShortcut::None;
}

} // namespace real::editor
