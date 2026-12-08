#ifndef REAL_EDITOR_LIGHTING_HPP
#define REAL_EDITOR_LIGHTING_HPP

#include "real/render/renderer.hpp"

#include <glm/vec3.hpp>

#include <span>

namespace real::editor {

// A light's colour as the Lighting panel edits it: a tint whose brightest channel is 1 and a
// strength, so that the strength can have a logarithmic slider of its own. Linear, not
// sRGB-encoded.
struct TintedStrength {
    glm::vec3 tint{1.0F, 1.0F, 1.0F};
    float strength = 0.0F;
};

// Splits color, whose channels are not negative, into its brightest channel as the strength and
// the colour divided by it as the tint. Black has a white tint and no strength.
[[nodiscard]] TintedStrength splitStrength(const glm::vec3& color);

// What the Lighting panel edits: the frame's directional light as where it is in the sky, a colour
// and an illuminance in lux, and the ambient light's sky and ground, each a colour and a luminance
// in nits. Colours are linear, not sRGB-encoded, each channel from 0 to 1.
struct Lighting {
    // In radians, as lightDirection() takes them: elevation from 0 at the horizon to pi/2 straight
    // overhead, azimuth from 0 towards -Z, turning clockwise seen from above.
    float elevation = 0.0F;
    float azimuth = 0.0F;
    glm::vec3 color{1.0F, 1.0F, 1.0F};
    float illuminance = 0.0F;
    TintedStrength sky;
    TintedStrength ground;
};

[[nodiscard]] render::DirectionalLight directionalLight(const Lighting& lighting);
[[nodiscard]] render::AmbientLight ambientLight(const Lighting& lighting);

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
// the default: the renderer's default light's colour and strength, its ambient light and the
// camera's default exposure, with the light 45 degrees up, to the right of and behind a camera
// with no yaw, so that shadows fall to the left of what casts them rather than hidden behind it.
// Overcast and sunset are typical values for their skies, with exposures that show a mid-grey
// surface about as bright as noon does.
[[nodiscard]] std::span<const LightingPreset> lightingPresets();

// The preset's light and ambient light, its angles turned to radians and its ambient colours split
// into tints and strengths.
[[nodiscard]] Lighting lightingOf(const LightingPreset& preset);

// The first of lightingPresets().
[[nodiscard]] Lighting defaultLighting();

} // namespace real::editor

#endif // REAL_EDITOR_LIGHTING_HPP
