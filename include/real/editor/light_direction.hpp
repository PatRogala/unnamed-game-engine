#ifndef REAL_EDITOR_LIGHT_DIRECTION_HPP
#define REAL_EDITOR_LIGHT_DIRECTION_HPP

#include <glm/vec3.hpp>

namespace real::editor {

// The way a directional light travels (see CONTEXT.md), one unit long, for a light seen in the sky
// at an elevation and an azimuth, both in radians. Elevation is 0 at the horizon and pi/2 straight
// overhead, where the light travels straight down, along -Y. Azimuth turns about world +Y: 0
// puts the light towards -Z, the way a camera with no yaw looks (docs/math-conventions.md), and it
// turns clockwise seen from above, as a compass bearing does, so pi/2 puts the light towards +X.
[[nodiscard]] glm::vec3 lightDirection(float elevation, float azimuth);

} // namespace real::editor

#endif // REAL_EDITOR_LIGHT_DIRECTION_HPP
