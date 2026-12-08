#include "real/editor/outliner.hpp"

#include "real/editor/model_cache.hpp"
#include "real/editor/pinned_panel.hpp"
#include "real/scene/scene.hpp"

#include <format>
#include <string>
#include <utility>

#include <imgui.h>

namespace real::editor {

void showOutliner(const scene::Scene& scene, const ModelCache& models, scene::ObjectId& selection) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    const float margin = ImGui::GetFontSize() / 2.0F;
    // In the top-left corner, opposite the stats overlay. A fixed size rather than one that grows
    // with the list, so that there is always empty space to click and a long list scrolls.
    ImGui::SetNextWindowPos({viewport.WorkPos.x + margin, viewport.WorkPos.y + margin},
                            ImGuiCond_Always);
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * kOutlinerWidthInLines,
                              ImGui::GetFontSize() * kOutlinerHeightInLines},
                             ImGuiCond_Always);
    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoDocking;
    if (!ImGui::Begin("Outliner", nullptr, kFlags)) {
        ImGui::End();
        return;
    }

    // A child that fills the panel, so that a click on its empty space can be told from one on the
    // title bar.
    if (ImGui::BeginChild("objects")) {
        for (const scene::SceneObject& object : scene.objects()) {
            // Pushed by ID, so that objects with the same name are told apart.
            ImGui::PushID(static_cast<int>(std::to_underlying(object.id)));
            const bool loaded = models.find(object.model) != nullptr;
            if (!loaded) {
                ImGui::PushStyleColor(ImGuiCol_Text, kNotLoadedColor);
            }
            const std::string label =
                loaded ? object.name : std::format("{} (not loaded)", object.name);
            if (ImGui::Selectable(label.c_str(), object.id == selection)) {
                selection = object.id;
            }
            if (!loaded) {
                ImGui::PopStyleColor();
            }
            ImGui::PopID();
        }
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGui::IsAnyItemHovered()) {
            selection = scene::kNoObject;
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace real::editor
