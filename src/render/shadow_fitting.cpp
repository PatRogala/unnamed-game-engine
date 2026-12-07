#include "real/render/shadow_fitting.hpp"

#include "real/assert.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>

namespace real::render {

namespace {

// How far beyond the near side of the view's bounding sphere, towards the light, the shadow map
// still records what blocks the light: far enough for a tall building or a hillside outside the
// view to cast its shadow into it. A 32-bit float depth spread over this range is still precise to
// well under a millimetre.
constexpr float kCasterReach = 1000.0F;

// Above this, the light points so nearly straight up or down that world +Y cannot serve as the
// shadow map's up direction: the cross product glm::lookAt takes with it would be too short to
// normalize reliably.
constexpr float kNearlyVertical = 0.99F;

} // namespace

BoundingSphere viewBoundingSphere(const Camera& camera, float aspectRatio, float shadowDistance) {
    REAL_ASSERT(aspectRatio > 0.0F, "the aspect ratio must be positive");
    REAL_ASSERT(std::isfinite(shadowDistance) && shadowDistance > camera.nearPlane,
                "the shadow distance must be finite and beyond the camera's near plane");
    // Each corner of the view at a distance z in front of the camera lies z × k from its line of
    // sight, where k is the tangent of half the diagonal field of view. A centre on the line of
    // sight at a distance c is equally far from the near plane's corners and the shadow distance's
    // where (c − n)² + (n k)² = (d − c)² + (d k)², that is at c = (n + d)(1 + k²) / 2. If that is
    // beyond d, the sphere through the far corners alone, centred at d, already holds the near
    // ones.
    const float nearPlane = camera.nearPlane;
    const float halfHeight = std::tan(camera.verticalFieldOfView / 2.0F);
    const float k = halfHeight * std::sqrt(1.0F + (aspectRatio * aspectRatio));
    const float centerDistance =
        std::min((nearPlane + shadowDistance) * (1.0F + (k * k)) / 2.0F, shadowDistance);
    const float farOffAxis = shadowDistance * k;
    const float alongAxis = shadowDistance - centerDistance;

    const glm::vec3 forward = camera.orientation * glm::vec3{0.0F, 0.0F, -1.0F};
    return {.center = camera.position + (forward * centerDistance),
            .radius = std::sqrt((alongAxis * alongAxis) + (farOffAxis * farOffAxis))};
}

float shadowTexelSize(const Camera& camera, float aspectRatio, float shadowDistance,
                      int shadowMapSize) {
    REAL_ASSERT(shadowMapSize > 0, "the shadow map must have at least one texel");
    const BoundingSphere sphere = viewBoundingSphere(camera, aspectRatio, shadowDistance);
    return 2.0F * sphere.radius / static_cast<float>(shadowMapSize);
}

glm::mat4 shadowClipFromWorld(const Camera& camera, float aspectRatio, glm::vec3 lightDirection,
                              float shadowDistance, int shadowMapSize) {
    REAL_ASSERT(glm::dot(lightDirection, lightDirection) > 0.0F,
                "the light's direction must not be zero");
    REAL_ASSERT(shadowMapSize > 0, "the shadow map must have at least one texel");

    // The light's view turns the world without moving it, so that the texel grid below is fixed
    // in the world and only the sphere's centre moves across it.
    const glm::vec3 forward = glm::normalize(lightDirection);
    const glm::vec3 up = std::abs(forward.y) > kNearlyVertical ? glm::vec3{0.0F, 0.0F, 1.0F}
                                                               : glm::vec3{0.0F, 1.0F, 0.0F};
    const glm::mat4 lightViewFromWorld = glm::lookAt(glm::vec3{0.0F}, forward, up);

    const BoundingSphere sphere = viewBoundingSphere(camera, aspectRatio, shadowDistance);
    const float texelSize = shadowTexelSize(camera, aspectRatio, shadowDistance, shadowMapSize);
    glm::vec3 center{lightViewFromWorld * glm::vec4{sphere.center, 1.0F}};
    center.x = std::round(center.x / texelSize) * texelSize;
    center.y = std::round(center.y / texelSize) * texelSize;

    // The light's view looks down -Z, so distances along it are -z.
    const float radius = sphere.radius;
    const float nearDistance = -center.z - radius - kCasterReach;
    const float farDistance = -center.z + radius;
    const glm::mat4 projection = glm::ortho(center.x - radius, center.x + radius, center.y - radius,
                                            center.y + radius, nearDistance, farDistance);
    // Reversed-Z, as clipFromView() does it: z' = w − z turns depth d into 1 − d.
    glm::mat4 reverseDepth{1.0F};
    reverseDepth[2][2] = -1.0F;
    reverseDepth[3][2] = 1.0F;
    return reverseDepth * projection * lightViewFromWorld;
}

} // namespace real::render
