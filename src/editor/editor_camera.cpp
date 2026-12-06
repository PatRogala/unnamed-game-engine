#include "real/editor/editor_camera.hpp"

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

EditorCamera::EditorCamera(const render::Camera& camera, float pivotDistance) : m_camera{camera} {
    REAL_ASSERT(std::abs(glm::length(camera.orientation) - 1.0F) < 1e-3F,
                "the camera's orientation must be a unit quaternion");
    REAL_ASSERT(isFinite(camera.position), "the camera's position must be finite");
    setPivotDistance(pivotDistance);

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

void EditorCamera::update(const FlyCameraInput& input, std::chrono::nanoseconds frameTime) {
    REAL_ASSERT(frameTime >= std::chrono::nanoseconds::zero(), "frame time must not be negative");
    REAL_ASSERT(isFinite(input.move) && isFinite(input.look) && std::isfinite(input.speedSteps),
                "fly camera input must be finite");
    REAL_ASSERT(glm::all(glm::lessThanEqual(glm::abs(input.move), glm::vec3{1.0F})),
                "each component of move must be between -1 and 1");

    turn(input.look);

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

void EditorCamera::orbit(const glm::vec2& look) {
    REAL_ASSERT(isFinite(look), "orbit input must be finite");
    const glm::vec3 fixedPivot = pivot();
    turn(look);
    m_camera.position = fixedPivot - (m_camera.orientation * kForward * m_pivotDistance);
}

glm::vec3 EditorCamera::pivot() const noexcept {
    return m_camera.position + (m_camera.orientation * kForward * m_pivotDistance);
}

void EditorCamera::setPosition(const glm::vec3& position) {
    REAL_ASSERT(isFinite(position), "the position must be finite");
    m_camera.position = position;
}

void EditorCamera::setYaw(float yaw) {
    REAL_ASSERT(std::isfinite(yaw), "yaw must be finite");
    m_yaw = wrapAngle(yaw);
    updateOrientation();
}

void EditorCamera::setPitch(float pitch) {
    REAL_ASSERT(std::isfinite(pitch), "pitch must be finite");
    m_pitch = std::clamp(pitch, -kMaxPitch, kMaxPitch);
    updateOrientation();
}

void EditorCamera::setVerticalFieldOfView(float verticalFieldOfView) {
    REAL_ASSERT(verticalFieldOfView > 0.0F && verticalFieldOfView < std::numbers::pi_v<float>,
                "the vertical field of view must be between 0 and pi");
    m_camera.verticalFieldOfView = verticalFieldOfView;
}

void EditorCamera::setSpeed(float speed) {
    REAL_ASSERT(std::isfinite(speed), "speed must be finite");
    m_speed = std::clamp(speed, kMinSpeed, kMaxSpeed);
}

void EditorCamera::setSensitivity(float sensitivity) {
    REAL_ASSERT(std::isfinite(sensitivity) && sensitivity > 0.0F,
                "sensitivity must be finite and greater than 0");
    m_sensitivity = sensitivity;
}

void EditorCamera::setPivotDistance(float pivotDistance) {
    REAL_ASSERT(std::isfinite(pivotDistance) && pivotDistance > 0.0F,
                "the pivot distance must be finite and greater than 0");
    m_pivotDistance = std::clamp(pivotDistance, kMinPivotDistance, kMaxPivotDistance);
}

void EditorCamera::turn(const glm::vec2& look) {
    // The mouse's +x is to the right and its +y down, while a positive yaw turns left and a
    // positive pitch looks up, so both are subtracted.
    m_yaw = wrapAngle(m_yaw - (look.x * m_sensitivity));
    m_pitch = std::clamp(m_pitch - (look.y * m_sensitivity), -kMaxPitch, kMaxPitch);
    updateOrientation();
}

void EditorCamera::updateOrientation() {
    // Yaw about world +Y, then pitch about the camera's own right axis; never a turn about its
    // forward axis, so there is no roll to accumulate.
    m_camera.orientation = glm::angleAxis(m_yaw, kWorldUp) * glm::angleAxis(m_pitch, kRight);
}

} // namespace real::editor
