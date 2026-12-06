#include "real/render/camera.hpp"

#include "real/assert.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <numbers>

namespace real::render {

glm::mat4 viewFromWorld(const Camera& camera) {
    REAL_ASSERT(std::abs(glm::length(camera.orientation) - 1.0F) < 1e-3F,
                "the camera's orientation must be a unit quaternion");
    // The inverse of translate(position) * rotate(orientation). For a unit quaternion the
    // conjugate is the inverse rotation.
    return glm::mat4_cast(glm::conjugate(camera.orientation)) *
           glm::translate(glm::mat4{1.0F}, -camera.position);
}

glm::mat4 clipFromView(const Camera& camera, float aspectRatio) {
    REAL_ASSERT(camera.verticalFieldOfView > 0.0F &&
                    camera.verticalFieldOfView < std::numbers::pi_v<float>,
                "the vertical field of view must be between 0 and pi radians");
    REAL_ASSERT(camera.nearPlane > 0.0F, "the near plane must be in front of the camera");
    REAL_ASSERT(aspectRatio > 0.0F, "the aspect ratio must be positive");
    // Reversed-Z (docs/math-conventions.md): replacing clip-space z by w - z turns NDC depth d
    // into 1 - d, so GLM's near plane at 0 moves to 1 and the distance towards 0. GLM's infinite
    // projection gives z = -viewZ - near and w = -viewZ, so the reversed z is exactly the near
    // plane's distance and NDC depth is near / distance.
    glm::mat4 reverseDepth{1.0F};
    reverseDepth[2][2] = -1.0F; // z' = -z ...
    reverseDepth[3][2] = 1.0F;  // ... + w
    return reverseDepth *
           glm::infinitePerspective(camera.verticalFieldOfView, aspectRatio, camera.nearPlane);
}

float exposureMultiplier(const Camera& camera) {
    REAL_ASSERT(std::isfinite(camera.ev100), "the camera's exposure must be finite");
    // 1.2 is 78 / (100 × 0.65): a saturation-based sensitivity of ISO 100 with a lens that lets
    // 65% of the light through.
    constexpr float kSaturationFactor = 1.2F;
    return 1.0F / (kSaturationFactor * std::exp2(camera.ev100));
}

} // namespace real::render
