#include "real/editor/gizmo.hpp"

#include "real/assert.hpp"
#include "real/editor/pinned_panel.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/key.hpp"
#include "real/render/camera.hpp"
#include "real/scene/scene.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <cmath>
#include <numbers>
#include <optional>

// ImGuizmo's header uses ImGui's types without including imgui.h itself.
// clang-format off
#include <imgui.h>
#include <ImGuizmo.h>
// clang-format on

namespace real::editor {

std::optional<GizmoOperation> gizmoOperationShortcut(const platform::InputState& input,
                                                     bool shortcutsApply) {
    using platform::Key;
    if (!shortcutsApply || input.isHeld(Key::LeftCtrl) || input.isHeld(Key::RightCtrl)) {
        return std::nullopt;
    }
    if (input.wasPressed(Key::W)) {
        return GizmoOperation::Move;
    }
    if (input.wasPressed(Key::E)) {
        return GizmoOperation::Rotate;
    }
    if (input.wasPressed(Key::R)) {
        return GizmoOperation::Scale;
    }
    return std::nullopt;
}

glm::vec3 gizmoSnap(GizmoOperation operation) noexcept {
    constexpr float kMetres = 0.25F;
    constexpr float kDegrees = 15.0F;
    constexpr float kScale = 0.1F;
    switch (operation) {
    case GizmoOperation::Move:
        return glm::vec3{kMetres};
    case GizmoOperation::Rotate:
        return glm::vec3{kDegrees};
    case GizmoOperation::Scale:
        return glm::vec3{kScale};
    }
    return glm::vec3{0.0F};
}

glm::mat4 gizmoClipFromView(const render::Camera& camera, float aspectRatio) {
    REAL_ASSERT(camera.verticalFieldOfView > 0.0F &&
                    camera.verticalFieldOfView < std::numbers::pi_v<float>,
                "the vertical field of view must be between 0 and pi radians");
    REAL_ASSERT(camera.nearPlane > 0.0F, "the near plane must be in front of the camera");
    REAL_ASSERT(aspectRatio > 0.0F, "the aspect ratio must be positive");
    // Far enough that the gizmo of anything in view is drawn; only depth depends on it.
    constexpr float kFarPerNear = 1.0e6F;
    return glm::perspective(camera.verticalFieldOfView, aspectRatio, camera.nearPlane,
                            camera.nearPlane * kFarPerNear);
}

void showGizmoPanel(GizmoSettings& settings) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    const float margin = ImGui::GetFontSize() / 2.0F;
    ImGui::SetNextWindowPos(
        {viewport.WorkPos.x + (viewport.WorkSize.x / 2.0F), viewport.WorkPos.y + margin},
        ImGuiCond_Always, {0.5F, 0.0F});
    if (!ImGui::Begin("Gizmo", nullptr, kPinnedPanelFlags)) {
        ImGui::End();
        return;
    }
    const auto operationButton = [&settings](const char* label, GizmoOperation operation) {
        if (ImGui::RadioButton(label, settings.operation == operation)) {
            settings.operation = operation;
        }
    };
    operationButton("Move (W)", GizmoOperation::Move);
    ImGui::SameLine();
    operationButton("Rotate (E)", GizmoOperation::Rotate);
    ImGui::SameLine();
    operationButton("Scale (R)", GizmoOperation::Scale);

    // Scaling is always along the selection's own axes.
    ImGui::BeginDisabled(settings.operation == GizmoOperation::Scale);
    if (ImGui::RadioButton("Local axes", settings.axes == GizmoAxes::Local)) {
        settings.axes = GizmoAxes::Local;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("World axes", settings.axes == GizmoAxes::World)) {
        settings.axes = GizmoAxes::World;
    }
    ImGui::EndDisabled();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextUnformatted("Hold Ctrl to snap");
    ImGui::PopStyleColor();
    ImGui::End();
}

namespace {

ImGuizmo::OPERATION imGuizmoOperation(GizmoOperation operation) {
    switch (operation) {
    case GizmoOperation::Move:
        return ImGuizmo::TRANSLATE;
    case GizmoOperation::Rotate:
        return ImGuizmo::ROTATE;
    case GizmoOperation::Scale:
        return ImGuizmo::SCALE;
    }
    return ImGuizmo::TRANSLATE;
}

ImGuizmo::MODE imGuizmoMode(GizmoAxes axes) {
    return axes == GizmoAxes::Local ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
}

// A drag far behind the camera, or scaling to nothing, can give a transform that is no longer
// finite; such a step is dropped rather than applied.
bool isFinite(const glm::mat4& matrix) {
    for (glm::length_t column = 0; column < 4; ++column) {
        for (glm::length_t row = 0; row < 4; ++row) {
            if (!std::isfinite(matrix[column][row])) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

GizmoMouse Gizmo::mouse() const {
    if (!m_shown) {
        return {};
    }
    // IsOver() tests this frame's cursor against the handles as they were last drawn.
    return {.hovered = ImGuizmo::IsOver(), .dragging = ImGuizmo::IsUsing()};
}

void Gizmo::show(scene::Scene& scene, scene::ObjectId selection, const render::Camera& camera,
                 float aspectRatio, const GizmoSettings& settings, bool usable, bool snapping) {
    const scene::SceneObject* object = scene.find(selection);
    m_shown = object != nullptr;
    // Disabling it also cancels a drag that runs.
    ImGuizmo::Enable(usable && m_shown);
    if (!m_shown) {
        return;
    }

    // Draws into a window of its own that covers the main viewport and takes no input.
    ImGuizmo::BeginFrame();
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    ImGuizmo::SetRect(viewport.Pos.x, viewport.Pos.y, viewport.Size.x, viewport.Size.y);

    // ImGuizmo's matrices are 16 floats in the same column-major order as GLM's.
    const glm::mat4 view = render::viewFromWorld(camera);
    const glm::mat4 projection = gizmoClipFromView(camera, aspectRatio);
    const glm::vec3 snap = gizmoSnap(settings.operation);
    glm::mat4 transform = object->transform;
    if (ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection),
                             imGuizmoOperation(settings.operation), imGuizmoMode(settings.axes),
                             glm::value_ptr(transform), nullptr,
                             snapping ? glm::value_ptr(snap) : nullptr) &&
        isFinite(transform)) {
        scene.setTransform(selection, transform);
    }
}

} // namespace real::editor
