#include "real/editor/light_direction.hpp"

#include <cmath>

namespace real::editor {

glm::vec3 lightDirection(float elevation, float azimuth) {
    const float horizontal = std::cos(elevation);
    const glm::vec3 towardsLight{std::sin(azimuth) * horizontal, std::sin(elevation),
                                 -std::cos(azimuth) * horizontal};
    return -towardsLight;
}

} // namespace real::editor
