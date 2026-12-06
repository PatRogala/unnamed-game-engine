#ifndef REAL_RENDER_CAMERA_HPP
#define REAL_RENDER_CAMERA_HPP

#include <glm/ext/quaternion_float.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <numbers>

namespace real::render {

// The point of view a frame is rendered from (see CONTEXT.md). The renderer turns it into the
// matrices below; see docs/adr/0014-camera-and-transforms-on-the-gpu.md.
struct Camera {
    // In world space, in metres.
    glm::vec3 position{0.0F, 0.0F, 0.0F};
    // The camera's rotation in world space; a unit quaternion. With no rotation the camera looks
    // down -Z with +Y up. glm::quatLookAt builds one from a direction to look in.
    glm::quat orientation{1.0F, 0.0F, 0.0F, 0.0F};
    // The angle between the bottom and the top edge of the view, in radians, between 0 and pi.
    // The horizontal angle follows from the window's shape.
    float verticalFieldOfView = std::numbers::pi_v<float> / 3.0F;
    // The distance in metres, greater than 0, below which nothing is drawn. There is no far
    // plane.
    float nearPlane = 0.1F;
    // How much of the scene's light the camera lets through (see "exposure" in CONTEXT.md), as
    // an exposure value at ISO 100 (EV100): each step up halves the light, as stopping a real
    // camera down does. The default suits a scene lit by a clear sun. Finite.
    float ev100 = 15.0F;
};

// The number the renderer multiplies the scene's light, in nits, by for the camera's exposure:
// 1 / (1.2 × 2^EV100), as Frostbite and Filament compute it from a camera's saturation-based
// sensitivity (docs/adr/0026-physically-based-shading-in-physical-light-units.md). An EV100 of
// -log2(1.2) gives 1.
[[nodiscard]] float exposureMultiplier(const Camera& camera);

// Maps world space to the camera's view space: the inverse of the camera's world transform.
[[nodiscard]] glm::mat4 viewFromWorld(const Camera& camera);

// Maps the camera's view space to clip space for a view aspectRatio times as wide as it is tall.
// Reversed-Z: the near plane maps to depth 1 and depth approaches 0 with distance, without a far
// plane (docs/math-conventions.md).
[[nodiscard]] glm::mat4 clipFromView(const Camera& camera, float aspectRatio);

} // namespace real::render

#endif // REAL_RENDER_CAMERA_HPP
