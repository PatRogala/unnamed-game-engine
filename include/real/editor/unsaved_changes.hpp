#ifndef REAL_EDITOR_UNSAVED_CHANGES_HPP
#define REAL_EDITOR_UNSAVED_CHANGES_HPP

#include "real/scene/scene.hpp"

#include <utility>

namespace real::editor {

// Whether the scene being edited has unsaved changes (see CONTEXT.md). Rather than every panel
// reporting its edits, the scene is compared with how it was when last compared, except while an
// edit is still going on; so a drag is one change, counted when let go, and what is not part of the
// scene, such as the camera, the selection or which panels are shown, is never a change
// (docs/adr/0032-saving-and-loading-scenes.md). An edit undone by hand still counts.
class UnsavedChanges {
  public:
    // None, for a new, empty scene.
    UnsavedChanges() = default;

    // None, for scene as it is.
    explicit UnsavedChanges(scene::Scene scene) : m_compared{std::move(scene)} {}

    // Forgets them, as when scene has just been saved, opened or made new.
    void clear(const scene::Scene& scene);

    // Counts a change if scene differs from when it was last compared, unless editing, as while a
    // drag or typing into a field goes on.
    void notice(const scene::Scene& scene, bool editing);

    [[nodiscard]] bool any() const noexcept {
        return m_any;
    }

  private:
    scene::Scene m_compared;
    bool m_any = false;
};

} // namespace real::editor

#endif // REAL_EDITOR_UNSAVED_CHANGES_HPP
