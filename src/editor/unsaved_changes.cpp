#include "real/editor/unsaved_changes.hpp"

#include "real/scene/scene.hpp"

namespace real::editor {

void UnsavedChanges::clear(const scene::Scene& scene) {
    m_compared = scene;
    m_any = false;
}

void UnsavedChanges::notice(const scene::Scene& scene, bool editing) {
    if (editing || scene == m_compared) {
        return;
    }
    m_compared = scene;
    m_any = true;
}

} // namespace real::editor
