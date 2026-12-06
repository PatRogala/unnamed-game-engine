#include "real/editor/framing.hpp"

#include "real/assert.hpp"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace real::editor {

Bounds boundsOf(std::span<const PlacedBox> boxes) {
    REAL_ASSERT(!boxes.empty(), "there must be at least one box to bound");
    constexpr float kInfinity = std::numeric_limits<float>::infinity();
    Bounds bounds{.min = glm::vec3{kInfinity}, .max = glm::vec3{-kInfinity}};
    for (const PlacedBox& placed : boxes) {
        const glm::vec3& low = placed.box.min;
        const glm::vec3& high = placed.box.max;
        for (const glm::vec3 corner :
             {low, glm::vec3{high.x, low.y, low.z}, glm::vec3{low.x, high.y, low.z},
              glm::vec3{high.x, high.y, low.z}, glm::vec3{low.x, low.y, high.z},
              glm::vec3{high.x, low.y, high.z}, glm::vec3{low.x, high.y, high.z}, high}) {
            const glm::vec3 point{placed.transform * glm::vec4{corner, 1.0F}};
            bounds.min = glm::min(bounds.min, point);
            bounds.max = glm::max(bounds.max, point);
        }
    }
    return bounds;
}

Framing frameBounds(const Bounds& bounds, float verticalFieldOfView, float aspectRatio) {
    REAL_ASSERT(verticalFieldOfView > 0.0F && verticalFieldOfView < std::numbers::pi_v<float>,
                "the vertical field of view must be between 0 and pi");
    REAL_ASSERT(aspectRatio > 0.0F, "the aspect ratio must be greater than 0");
    const float halfVertical = verticalFieldOfView / 2.0F;
    const float halfHorizontal = std::atan(std::tan(halfVertical) * aspectRatio);
    const float radius = glm::distance(bounds.min, bounds.max) / 2.0F;
    return {.pivot = (bounds.min + bounds.max) / 2.0F,
            .pivotDistance = radius / std::sin(std::min(halfVertical, halfHorizontal))};
}

} // namespace real::editor
