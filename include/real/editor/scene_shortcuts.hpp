#ifndef REAL_EDITOR_SCENE_SHORTCUTS_HPP
#define REAL_EDITOR_SCENE_SHORTCUTS_HPP

#include <cstdint>

namespace real::platform {
class InputState;
} // namespace real::platform

namespace real::editor {

// An editing or File menu action that a key starts (docs/adr/0031-editing-scenes.md,
// docs/adr/0032-saving-and-loading-scenes.md). Ctrl and Shift mean either of the two keys.
enum class SceneShortcut : std::uint8_t {
    None,
    // Ctrl+N: start a new, empty scene.
    NewScene,
    // Ctrl+O: choose a scene file to open.
    OpenScene,
    // Ctrl+S, without Shift: save the scene to its file.
    SaveScene,
    // Ctrl+Shift+S: choose a file to save the scene to.
    SaveSceneAs,
    // Ctrl+I: choose a model file to add to the scene.
    AddModel,
    // Delete.
    DeleteSelection,
    // Ctrl+D, with either Ctrl key.
    DuplicateSelection,
    // F, without Ctrl.
    FrameSelection,
};

// The editing shortcut pressed this frame, or None when shortcutsApply is false, as
// InputOwnership::shortcuts is during a camera drag and while the tool UI is typing into a text
// field (docs/adr/0018-input-ownership-between-tool-ui-and-fly-camera.md). Keys are physical keys.
// If several are pressed in one frame, deleting wins over duplicating, duplicating over framing,
// and framing over the rest.
[[nodiscard]] SceneShortcut sceneShortcut(const platform::InputState& input, bool shortcutsApply);

} // namespace real::editor

#endif // REAL_EDITOR_SCENE_SHORTCUTS_HPP
