#include "real/editor/lighting.hpp"

#include "real/editor/light_direction.hpp"
#include "real/render/camera.hpp"

#include <glm/trigonometric.hpp>

#include <algorithm>
#include <array>

namespace real::editor {

TintedStrength splitStrength(const glm::vec3& color) {
    const float strength = std::max({color.x, color.y, color.z});
    return {.tint = strength > 0.0F ? color / strength : glm::vec3{1.0F, 1.0F, 1.0F},
            .strength = strength};
}

render::DirectionalLight directionalLight(const scene::DirectionalLight& light) {
    return {.direction = lightDirection(light.elevation, light.azimuth),
            .color = light.color,
            .illuminance = light.illuminance};
}

render::AmbientLight ambientLight(const scene::AmbientLight& ambient) {
    return {.sky = ambient.skyColor * ambient.skyLuminance,
            .ground = ambient.groundColor * ambient.groundLuminance};
}

std::span<const LightingPreset> lightingPresets() {
    static const std::array presets{
        LightingPreset{.name = "Noon",
                       .elevationDegrees = 45.0F,
                       .azimuthDegrees = 120.0F,
                       .color = render::DirectionalLight{}.color,
                       .illuminance = render::DirectionalLight{}.illuminance,
                       .ambient = render::AmbientLight{},
                       .ev100 = render::Camera{}.ev100},
        // The sun is hidden, high behind the camera; what is left of it through the clouds still
        // gives the scene a side that is a little brighter. The light comes mostly from a grey
        // sky.
        LightingPreset{
            .name = "Overcast",
            .elevationDegrees = 63.0F,
            .azimuthDegrees = 180.0F,
            .color = {1.0F, 1.0F, 1.0F},
            .illuminance = 2'000.0F,
            .ambient = {.sky = {3'900.0F, 4'000.0F, 4'200.0F}, .ground = {800.0F, 800.0F, 750.0F}},
            .ev100 = 12.0F},
        // A low, orange sun about 5 degrees above the horizon, from behind the camera's left,
        // under a dim sky that is still blue overhead.
        LightingPreset{
            .name = "Sunset",
            .elevationDegrees = 5.0F,
            .azimuthDegrees = 225.0F,
            .color = {1.0F, 0.5F, 0.25F},
            .illuminance = 8'000.0F,
            .ambient = {.sky = {300.0F, 300.0F, 450.0F}, .ground = {80.0F, 60.0F, 40.0F}},
            .ev100 = 11.0F},
    };
    return presets;
}

void applyPreset(const LightingPreset& preset, scene::Lighting& lighting) {
    lighting.light = {.elevation = glm::radians(preset.elevationDegrees),
                      .azimuth = glm::radians(preset.azimuthDegrees),
                      .color = preset.color,
                      .illuminance = preset.illuminance};
    const TintedStrength sky = splitStrength(preset.ambient.sky);
    const TintedStrength ground = splitStrength(preset.ambient.ground);
    lighting.ambient = {.skyColor = sky.tint,
                        .skyLuminance = sky.strength,
                        .groundColor = ground.tint,
                        .groundLuminance = ground.strength};
    lighting.ev100 = preset.ev100;
}

} // namespace real::editor
