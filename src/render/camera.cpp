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
    return glm::infinitePerspective(camera.verticalFieldOfView, aspectRatio, camera.nearPlane);
}

} // namespace real::render
