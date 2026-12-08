#ifndef REAL_EDITOR_PINNED_PANEL_HPP
#define REAL_EDITOR_PINNED_PANEL_HPP

#include <imgui.h>

namespace real::editor {

// The flags of a panel pinned to the window: placed again every frame, at a corner or an edge, so
// that it follows the window's edges when the window is resized, and sized to its contents.
inline constexpr ImGuiWindowFlags kPinnedPanelFlags =
    ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking;

// The colour panels show an object whose model is not loaded in, an amber that stands out from the
// default text on the dark theme without reading as an error to fix at once.
inline constexpr ImVec4 kNotLoadedColor{1.0F, 0.7F, 0.3F, 1.0F};

} // namespace real::editor

#endif // REAL_EDITOR_PINNED_PANEL_HPP
