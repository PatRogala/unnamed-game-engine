#ifndef REAL_EDITOR_LIGHTING_PANEL_HPP
#define REAL_EDITOR_LIGHTING_PANEL_HPP

#include "real/editor/environments.hpp"
#include "real/editor/lighting.hpp"
#include "real/scene/lighting.hpp"

namespace real::editor {

// The Lighting panel, pinned to the window's bottom-right corner, which edits the scene's lighting:
// the light's elevation and azimuth in degrees, its colour and illuminance in lux, and the ambient
// light's sky and ground, each a colour and a luminance in nits, applied from this frame on, so
// that normals and shadows can be checked by moving the light
// (docs/adr/0026-physically-based-shading-in-physical-light-units.md,
// docs/adr/0028-directional-light-shadows.md). Each of lightingPresets() has a button that sets all
// of them and the exposure. Below them, the environment's controls
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md), which the presets leave alone:
// which environment, if any, its yaw in degrees, whether it is shown behind the scene, and how
// bright it is made. A choice whose environment could not be made is greyed out. While an
// environment is chosen it lights the scene instead of the ambient light, whose controls are then
// greyed out. The brightness sliders show editedBrightness, which becomes the scene's brightness
// once a slider is let go rather than on every step of a drag, since making an environment takes a
// while; matchBrightness() then makes it. Call it between the tool UI's beginFrame() and
// endFrame().
void showLightingPanel(scene::Lighting& lighting, EnvironmentBrightness& editedBrightness,
                       const Environments& environments);

} // namespace real::editor

#endif // REAL_EDITOR_LIGHTING_PANEL_HPP
