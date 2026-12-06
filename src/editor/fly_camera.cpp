#include "real/editor/fly_camera.hpp"

#include "real/assert.hpp"

#include <glm/common.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/quaternion_geometric.hpp>
#include <glm/ext/quaternion_trigonometric.hpp>
#include <glm/geometric.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <cmath>

namespace real::editor {

namespace {

constexpr glm::vec3 kWorldUp{0.0F, 1.0F, 0.0F};
constexpr glm::vec3 kForward{0.0F, 0.0F, -1.0F};
constexpr glm::vec3 kRight{1.0F, 0.0F, 0.0F};

// Within -pi to pi, so the yaw keeps its float precision however long the camera turns one way.
float wrapAngle(float angle) {
    return std::remainder(angle, 2.0F * std::numbers::pi_v<float>);
}

template <glm::length_t Length>
bool isFinite(const glm::vec<Length, float>& vector) {
    return !glm::any(glm::isinf(vector)) && !glm::any(glm::isnan(vector));
}

} // namespace

FlyCamera::FlyCamera(const render::Camera& camera) : m_camera{camera} {
    REAL_ASSERT(std::abs(glm::length(camera.orientation) - 1.0F) < 1e-3F,
                "the camera's orientation must be a unit quaternion");
    REAL_ASSERT(isFinite(camera.position), "the camera's position must be finite");

    const glm::vec3 forward = camera.orientation * kForward;
    const float horizontalLength = std::hypot(forward.x, forward.z);
    // Looking straight up or down, the forward axis has no heading left in it, but the right
    // axis, which is horizontal for a camera without roll, still does.
    constexpr float kMinHorizontalLength = 1e-4F;
    if (horizontalLength > kMinHorizontalLength) {
        m_yaw = std::atan2(-forward.x, -forward.z);
    } else {
        const glm::vec3 right = camera.orientation * kRight;
        m_yaw = std::atan2(-right.z, right.x);
    }
    m_pitch = std::clamp(std::atan2(forward.y, horizontalLength), -kMaxPitch, kMaxPitch);
    updateOrientation();
}

void FlyCamera::update(const FlyCameraInput& input, std::chrono::nanoseconds frameTime) {
    REAL_ASSERT(frameTime >= std::chrono::nanoseconds::zero(), "frame time must not be negative");
    REAL_ASSERT(isFinite(input.move) && isFinite(input.look) && std::isfinite(input.speedSteps),
                "fly camera input must be finite");
    REAL_ASSERT(glm::all(glm::lessThanEqual(glm::abs(input.move), glm::vec3{1.0F})),
                "each component of move must be between -1 and 1");

    // The mouse's +x is to the right and its +y down, while a positive yaw turns left and a
    // positive pitch looks up, so both are subtracted.
    m_yaw = wrapAngle(m_yaw - (input.look.x * m_sensitivity));
    m_pitch = std::clamp(m_pitch - (input.look.y * m_sensitivity), -kMaxPitch, kMaxPitch);
    updateOrientation();

    m_speed =
        std::clamp(m_speed * std::pow(kSpeedStepFactor, input.speedSteps), kMinSpeed, kMaxSpeed);

    glm::vec3 move = input.move;
    const float moveLength = glm::length(move);
    if (moveLength > 1.0F) {
        move /= moveLength;
    }
    const glm::vec3 direction = (m_camera.orientation * kRight * move.x) + (kWorldUp * move.y) +
                                (m_camera.orientation * kForward * move.z);
    const float speed = input.fast ? m_speed * kFastMultiplier : m_speed;
    const std::chrono::duration<float> seconds =
        std::min<std::chrono::nanoseconds>(frameTime, kMaxFrameTime);
    m_camera.position += direction * (speed * seconds.count());
}

void FlyCamera::updateOrientation() {
    // Yaw about world +Y, then pitch about the camera's own right axis; never a turn about its
    // forward axis, so there is no roll to accumulate.
    m_camera.orientation = glm::angleAxis(m_yaw, kWorldUp) * glm::angleAxis(m_pitch, kRight);
}

} // namespace real::editor
