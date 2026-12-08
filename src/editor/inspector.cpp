#include "real/editor/inspector.hpp"

#include "real/editor/error.hpp"
#include "real/editor/model_cache.hpp"
#include "real/editor/outliner.hpp"
#include "real/editor/pinned_panel.hpp"
#include "real/editor/transform_components.hpp"
#include "real/io/utf8_path.hpp"
#include "real/scene/scene.hpp"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <cfloat>
#include <cmath>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include <imgui.h>
#include <imgui_stdlib.h>

namespace real::editor {

TransformComponents InspectedTransform::components(scene::ObjectId object,
                                                   const glm::mat4& transform) {
    if (object == m_object && transform == m_transform) {
        return m_components;
    }
    return decomposeTransform(transform);
}

glm::mat4 InspectedTransform::edit(scene::ObjectId object, const TransformComponents& components) {
    m_object = object;
    m_components = components;
    m_transform = composeTransform(components);
    return m_transform;
}

namespace {

// Text in the colour of disabled controls, for what is shown but cannot be edited.
void textDimmed(const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
}

// Typing into a field accepts "inf" and "nan"; such an edit is dropped rather than applied.
bool isFinite(const glm::vec3& vector) {
    return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z);
}

} // namespace

void showInspector(scene::Scene& scene, const ModelCache& models, scene::ObjectId selection,
                   InspectedTransform& inspected) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    const float margin = ImGui::GetFontSize() / 2.0F;
    const float width = ImGui::GetFontSize() * kOutlinerWidthInLines;
    ImGui::SetNextWindowPos(
        {viewport.WorkPos.x + margin,
         viewport.WorkPos.y + (margin * 2.0F) + (ImGui::GetFontSize() * kOutlinerHeightInLines)},
        ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints({width, 0.0F}, {width, FLT_MAX});
    if (!ImGui::Begin("Inspector", nullptr, kPinnedPanelFlags)) {
        ImGui::End();
        return;
    }

    const scene::SceneObject* object = scene.find(selection);
    if (object == nullptr) {
        textDimmed("Nothing selected");
        ImGui::End();
        return;
    }

    // Copied, because object is not valid once the scene changes.
    std::string name = object->name;
    const glm::mat4 transform = object->transform;
    const std::filesystem::path model = object->model;

    // Pushed by ID, so that the name field forgets what was being typed when the selection changes.
    ImGui::PushID(static_cast<int>(std::to_underlying(selection)));
    if (ImGui::InputText("Name", &name)) {
        scene.rename(selection, std::move(name));
    }

    TransformComponents components = inspected.components(selection, transform);
    bool edited = false;
    constexpr float kMetresPerPixel = 0.01F;
    constexpr float kDegreesPerPixel = 0.5F;
    constexpr float kScalePerPixel = 0.01F;
    edited |=
        ImGui::DragFloat3("Position", &components.position.x, kMetresPerPixel, 0.0F, 0.0F, "%.3f");
    edited |=
        ImGui::DragFloat3("Rotation", &components.rotation.x, kDegreesPerPixel, 0.0F, 0.0F, "%.1f");
    edited |= ImGui::DragFloat3("Scale", &components.scale.x, kScalePerPixel, 0.0F, 0.0F, "%.3f");
    if (edited && isFinite(components.position) && isFinite(components.rotation) &&
        isFinite(components.scale)) {
        scene.setTransform(selection, inspected.edit(selection, components));
    }
    textDimmed(io::toUtf8(model));
    if (models.find(model) == nullptr) {
        const std::optional<Error> failure = models.failure(model);
        ImGui::PushStyleColor(ImGuiCol_Text, kNotLoadedColor);
        const std::string text =
            failure ? std::format("Not loaded: {}", toString(*failure)) : "Not loaded";
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::PopID();
    ImGui::End();
}

} // namespace real::editor
