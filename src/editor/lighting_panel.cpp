#include "real/editor/lighting_panel.hpp"

#include "real/editor/pinned_panel.hpp"
#include "real/log.hpp"

#include <glm/vec3.hpp>

#include <cmath>
#include <cstddef>
#include <optional>
#include <string>

#include <imgui.h>

namespace real::editor {

namespace {

// Shown while the mouse rests on the control drawn last.
void explain(const char* text) {
    if (ImGui::BeginItemTooltip()) {
        ImGui::TextUnformatted(text);
        ImGui::EndTooltip();
    }
}

void showEnvironmentControls(scene::Environment& environment,
                             EnvironmentBrightness& editedBrightness,
                             const Environments& environments) {
    const std::optional<std::size_t> current =
        environment.panorama ? environmentChoice(*environment.panorama) : std::nullopt;
    // A panorama the editor does not offer is shown by its file name.
    const char* preview = "None";
    if (current) {
        preview = kEnvironmentChoices.at(*current).name;
    } else if (environment.panorama) {
        preview = environment.panorama->c_str();
    }
    if (ImGui::BeginCombo("Environment", preview)) {
        if (ImGui::Selectable("None", !environment.panorama) && environment.panorama) {
            environment.panorama.reset();
            REAL_LOG_INFO(Editor, "no environment");
        }
        for (std::size_t index = 0; index < kEnvironmentChoices.size(); ++index) {
            const bool selected = current == index;
            ImGui::BeginDisabled(!environments.at(index).has_value());
            if (ImGui::Selectable(kEnvironmentChoices.at(index).name, selected) && !selected) {
                environment.panorama = std::string{kEnvironmentChoices.at(index).file};
                REAL_LOG_INFO(Editor, "environment {}", kEnvironmentChoices.at(index).name);
            }
            ImGui::EndDisabled();
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    float yaw = environment.yaw;
    if (ImGui::SliderAngle("Yaw", &yaw, -180.0F, 180.0F, "%.1f deg",
                           ImGuiSliderFlags_AlwaysClamp) &&
        std::isfinite(yaw)) {
        environment.yaw = yaw;
    }
    explain("Turns the environment about +Y, counterclockwise seen from\n"
            "above: at 90 deg what was towards +X is towards -Z");
    ImGui::Checkbox("Show as background", &environment.shown);

    // Logarithmic, as the panel's other light strengths are. Neither may reach 0.
    constexpr ImGuiSliderFlags kLogarithmic =
        ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp;
    const auto applyWhenLetGo = [](float edited, float& applied) {
        if (ImGui::IsItemDeactivatedAfterEdit() && std::isfinite(edited)) {
            applied = edited;
        }
    };
    ImGui::SliderFloat("Env. illuminance", &editedBrightness.illuminance, 100.0F, 150'000.0F,
                       "%.0f lux", kLogarithmic);
    applyWhenLetGo(editedBrightness.illuminance, environment.illuminance);
    explain("What the environment gives a surface facing up, once its sun is\n"
            "clamped away. A clear sky gives about 16 000 lux.");
    ImGui::SliderFloat("Clamp ceiling", &editedBrightness.luminanceCeiling, 0.1F, 1'000'000.0F,
                       "%.2f", kLogarithmic);
    applyWhenLetGo(editedBrightness.luminanceCeiling, environment.luminanceCeiling);
    explain("The luminance, in the panorama's own units, above which its pixels\n"
            "are dimmed, to keep its sun from lighting the scene a second time");
}

} // namespace

void showLightingPanel(scene::Lighting& lighting, EnvironmentBrightness& editedBrightness,
                       const Environments& environments) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    const float margin = ImGui::GetFontSize() / 2.0F;
    // In the bottom-right corner, out of the way of the other panels and the stats overlay.
    ImGui::SetNextWindowPos({viewport.WorkPos.x + viewport.WorkSize.x - margin,
                             viewport.WorkPos.y + viewport.WorkSize.y - margin},
                            ImGuiCond_Always, {1.0F, 1.0F});
    if (!ImGui::Begin("Lighting", nullptr, kPinnedPanelFlags)) {
        ImGui::End();
        return;
    }

    // Typing into a field accepts "inf" and "nan"; such an edit is dropped rather than applied.
    const auto finite = [](auto... values) { return (std::isfinite(values) && ...); };
    constexpr ImGuiSliderFlags kClamp = ImGuiSliderFlags_AlwaysClamp;
    // The values are linear, so ImGui's colour swatches show them darker than they are drawn.
    constexpr ImGuiColorEditFlags kLinear = ImGuiColorEditFlags_Float;

    float elevation = lighting.light.elevation;
    if (ImGui::SliderAngle("Elevation", &elevation, 0.0F, 90.0F, "%.1f deg", kClamp) &&
        finite(elevation)) {
        lighting.light.elevation = elevation;
    }
    explain("0 deg on the horizon, 90 deg straight overhead");
    float azimuth = lighting.light.azimuth;
    if (ImGui::SliderAngle("Azimuth", &azimuth, 0.0F, 360.0F, "%.1f deg", kClamp) &&
        finite(azimuth)) {
        lighting.light.azimuth = azimuth;
    }
    explain("0 deg towards -Z, where the camera looks with no yaw; turns clockwise\n"
            "seen from above, so 90 deg is towards +X");
    glm::vec3 color = lighting.light.color;
    if (ImGui::ColorEdit3("Colour", &color.x, kLinear) && finite(color.x, color.y, color.z)) {
        lighting.light.color = color;
    }
    // Logarithmic, since light in the real world spans many orders of magnitude: from a dim room
    // to a clear sun, from a night sky to a bright day's.
    constexpr ImGuiSliderFlags kLogarithmic = ImGuiSliderFlags_Logarithmic | kClamp;
    constexpr float kMaxIlluminance = 150'000.0F; // lux, a little above the brightest sun
    float illuminance = lighting.light.illuminance;
    if (ImGui::SliderFloat("Illuminance", &illuminance, 0.0F, kMaxIlluminance, "%.0f lux",
                           kLogarithmic) &&
        finite(illuminance)) {
        lighting.light.illuminance = illuminance;
    }
    constexpr float kMaxLuminance = 20'000.0F; // nits, a little above a bright sky
    const auto editTintedLuminance = [&](const char* colorLabel, const char* luminanceLabel,
                                         glm::vec3& tint, float& luminance) {
        glm::vec3 editedTint = tint;
        if (ImGui::ColorEdit3(colorLabel, &editedTint.x, kLinear) &&
            finite(editedTint.x, editedTint.y, editedTint.z)) {
            tint = editedTint;
        }
        float editedLuminance = luminance;
        if (ImGui::SliderFloat(luminanceLabel, &editedLuminance, 0.0F, kMaxLuminance, "%.0f nits",
                               kLogarithmic) &&
            finite(editedLuminance)) {
            luminance = editedLuminance;
        }
    };
    const bool environmentLights = chosenEnvironment(environments, lighting.environment) != nullptr;
    ImGui::BeginDisabled(environmentLights);
    scene::AmbientLight& ambient = lighting.ambient;
    editTintedLuminance("Sky colour", "Sky luminance", ambient.skyColor, ambient.skyLuminance);
    editTintedLuminance("Ground colour", "Ground luminance", ambient.groundColor,
                        ambient.groundLuminance);
    if (environmentLights) {
        ImGui::TextUnformatted("The environment lights the scene instead");
    }
    ImGui::EndDisabled();

    bool first = true;
    for (const LightingPreset& preset : lightingPresets()) {
        if (!first) {
            ImGui::SameLine();
        }
        first = false;
        if (ImGui::Button(preset.name)) {
            applyPreset(preset, lighting);
        }
    }
    ImGui::SeparatorText("Environment");
    showEnvironmentControls(lighting.environment, editedBrightness, environments);
    ImGui::End();
}

} // namespace real::editor
