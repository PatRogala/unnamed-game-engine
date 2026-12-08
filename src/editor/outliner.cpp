#include "real/editor/outliner.hpp"

#include "real/scene/scene.hpp"

#include <utility>

#include <imgui.h>

namespace real::editor {

void showOutliner(const scene::Scene& scene, scene::ObjectId& selection) {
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
            if (ImGui::Selectable(object.name.c_str(), object.id == selection)) {
                selection = object.id;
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
