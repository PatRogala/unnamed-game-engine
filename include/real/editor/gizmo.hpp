#ifndef REAL_EDITOR_GIZMO_HPP
#define REAL_EDITOR_GIZMO_HPP

#include "real/editor/input_ownership.hpp"
#include "real/scene/scene.hpp"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <optional>

namespace real::platform {
class InputState;
} // namespace real::platform

namespace real::render {
struct Camera;
} // namespace real::render

namespace real::editor {

// What dragging the gizmo (see CONTEXT.md) does to the selection.
enum class GizmoOperation : std::uint8_t {
    Move,
    Rotate,
    Scale,
};

// Whose axes the gizmo moves and rotates along. Scaling is always along the selection's own axes,
// since scaling along the world's would skew a rotated object.
enum class GizmoAxes : std::uint8_t {
    Local,
    World,
};

struct GizmoSettings {
    GizmoOperation operation = GizmoOperation::Move;
    GizmoAxes axes = GizmoAxes::World;
};

// The operation chosen by a key pressed this frame: W moves, E rotates and R scales, as in most
// editors. Nothing when shortcutsApply is false, as InputOwnership::shortcuts is during a drag and
// while the tool UI is typing into a text field, nor while either Ctrl is held, since Ctrl snaps.
// Keys are physical keys. If several are pressed in one frame, moving wins over rotating and
// rotating over scaling.
[[nodiscard]] std::optional<GizmoOperation>
gizmoOperationShortcut(const platform::InputState& input, bool shortcutsApply);

// The steps a gizmo drag snaps to while Ctrl is held, along each axis: 0.25 m when moving, 15
// degrees when rotating and 0.1 when scaling.
[[nodiscard]] glm::vec3 gizmoSnap(GizmoOperation operation) noexcept;

// The projection ImGuizmo is given: the camera's field of view and a view aspectRatio times as
// wide as it is tall, as render::clipFromView, but with depth from 0 at the near plane to 1 at a
// far plane a million times as far, not reversed-Z. ImGuizmo needs a finite, ordinary projection,
// and since a point's x, y and w in clip space do not depend on depth, it places every point on
// the same pixel as the camera's projection does (docs/adr/0031-editing-scenes.md).
[[nodiscard]] glm::mat4 gizmoClipFromView(const render::Camera& camera, float aspectRatio);

// The Gizmo panel, pinned to the top of the window: chooses the operation and the axes. Call it
// between the tool UI's beginFrame() and endFrame().
void showGizmoPanel(GizmoSettings& settings);

// The gizmo drawn over the selection with ImGuizmo, which keeps its own state between frames.
// Each frame, read mouse() after the tool UI's beginFrame() for arbitrateInput(), then call show().
class Gizmo {
  public:
    // Whether the cursor is over one of the handles of the gizmo as show() last drew it, and
    // whether a gizmo drag is running. Nothing while no gizmo was drawn in the previous frame.
    [[nodiscard]] GizmoMouse mouse() const;

    // Draws the gizmo over the selection, if any, as seen by camera in a view aspectRatio times as
    // wide as it is tall, and applies a drag of it to the selection's transform in scene. A drag
    // may start, or goes on, only while usable, as InputOwnership::gizmo is; otherwise a drag that
    // runs is cancelled, keeping what it did so far. While snapping, a drag moves, turns or
    // scales in the steps gizmoSnap() gives. Call it between the tool UI's beginFrame() and
    // endFrame().
    void show(scene::Scene& scene, scene::ObjectId selection, const render::Camera& camera,
              float aspectRatio, const GizmoSettings& settings, bool usable, bool snapping);

  private:
    bool m_shown = false;
};

} // namespace real::editor

#endif // REAL_EDITOR_GIZMO_HPP
