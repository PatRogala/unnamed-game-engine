#ifndef REAL_EDITOR_OUTLINER_HPP
#define REAL_EDITOR_OUTLINER_HPP

#include "real/editor/model_cache.hpp"
#include "real/scene/scene.hpp"

namespace real::editor {

// The outliner's size, in lines of text, so that it grows with the display scale like the text.
// The inspector, pinned below it, is as wide.
inline constexpr float kOutlinerWidthInLines = 16.0F;
inline constexpr float kOutlinerHeightInLines = 18.0F;

// The Outliner panel, pinned to the window's top-left corner: every object of scene by name, in the
// scene's order, with the selection highlighted and each object whose model is not in models marked
// as not loaded. Clicking an object makes it the selection, and
// clicking the panel's empty space below the objects clears it. Call it between the tool UI's
// beginFrame() and endFrame().
void showOutliner(const scene::Scene& scene, const ModelCache& models, scene::ObjectId& selection);

} // namespace real::editor

#endif // REAL_EDITOR_OUTLINER_HPP
