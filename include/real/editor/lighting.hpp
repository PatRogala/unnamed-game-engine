#ifndef REAL_EDITOR_LIGHTING_HPP
#define REAL_EDITOR_LIGHTING_HPP

#include "real/render/renderer.hpp"
#include "real/scene/lighting.hpp"

#include <glm/vec3.hpp>

#include <span>

namespace real::editor {

// A light's colour as a tint whose brightest channel is 1 and a strength, as scene::AmbientLight
// keeps the sky's and the ground's. Linear, not sRGB-encoded.
struct TintedStrength {
    glm::vec3 tint{1.0F, 1.0F, 1.0F};
    float strength = 0.0F;
};

// Splits color, whose channels are not negative, into its brightest channel as the strength and
// the colour divided by it as the tint. Black has a white tint and no strength.
[[nodiscard]] TintedStrength splitStrength(const glm::vec3& color);

// The frame's lights, from the scene's.
[[nodiscard]] render::DirectionalLight directionalLight(const scene::DirectionalLight& light);
[[nodiscard]] render::AmbientLight ambientLight(const scene::AmbientLight& ambient);

// A time of day the Lighting panel offers: a directional light where it stands in the sky, in
// degrees as the panel shows them, and an ambient light, in real-world units, and the exposure, in
// EV100, that a photographer would pick for them. Real light from noon to sunset spans more than
// the tone mapper can hold at one exposure, so a preset sets the camera's too.
struct LightingPreset {
    const char* name = "";
    float elevationDegrees = 0.0F;
    float azimuthDegrees = 0.0F;
    glm::vec3 color{1.0F, 1.0F, 1.0F};
    float illuminance = 0.0F;
    render::AmbientLight ambient;
    float ev100 = 0.0F;
};

// Noon, overcast and sunset, in the order the Lighting panel shows them. Noon comes first and is
// the scene's default lighting: the renderer's default light's colour and strength, its ambient
// light and the camera's default exposure, with the light 45 degrees up, to the right of and behind
// a camera with no yaw, so that shadows fall to the left of what casts them rather than hidden
// behind it.
// Overcast and sunset are typical values for their skies, with exposures that show a mid-grey
// surface about as bright as noon does.
[[nodiscard]] std::span<const LightingPreset> lightingPresets();

// Gives lighting the preset's light, ambient light and exposure, its angles turned to radians and
// its ambient colours split into tints and strengths. The environment is left as it was.
void applyPreset(const LightingPreset& preset, scene::Lighting& lighting);

} // namespace real::editor

#endif // REAL_EDITOR_LIGHTING_HPP
