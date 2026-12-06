#ifndef REAL_EDITOR_FLY_CAMERA_HPP
#define REAL_EDITOR_FLY_CAMERA_HPP

#include "real/render/camera.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <chrono>
#include <numbers>

namespace real::editor {

// What the person steering a fly camera (see CONTEXT.md) asks for in one frame. The application
// maps keys and the mouse to it; the fly camera never reads input devices itself.
struct FlyCameraInput {
    // x moves along the camera's right, y along world +Y, z along where the camera looks (up and
    // down included). Each component is between -1 and 1; a vector longer than 1, such as two
    // keys held at once, is shortened to 1 so moving diagonally is not faster.
    glm::vec3 move{0.0F, 0.0F, 0.0F};
    // How far the mouse moved, in window size units, as real::platform::InputState::mouseDelta()
    // reports it: +x is to the right and +y is down the window.
    glm::vec2 look{0.0F, 0.0F};
    // Wheel notches, as real::platform::InputState::wheelDelta() reports them. Positive raises the
    // speed.
    float speedSteps = 0.0F;
    // Moves kFastMultiplier times as fast this frame, without changing the stored speed.
    bool fast = false;
};

// Steers a render::Camera through world space. It keeps yaw and pitch rather than accumulating
// rotations into a quaternion, so the camera never rolls, and it never looks past straight up or
// straight down.
//
//   real::editor::FlyCamera flyCamera{initialCamera};
//   ...
//   flyCamera.update(input, frameTime);
//   frame.camera = flyCamera.camera();
class FlyCamera {
  public:
    static constexpr float kDefaultSpeed = 5.0F;          // metres per second
    static constexpr float kMinSpeed = 0.1F;              // metres per second
    static constexpr float kMaxSpeed = 100.0F;            // metres per second
    static constexpr float kSpeedStepFactor = 1.25F;      // the speed is multiplied by it per step
    static constexpr float kFastMultiplier = 4.0F;        // movement while FlyCameraInput::fast
    static constexpr float kDefaultSensitivity = 0.0025F; // radians per window size unit
    // 89 degrees: a little short of straight up or down, where yaw would lose its meaning.
    static constexpr float kMaxPitch = std::numbers::pi_v<float> * 89.0F / 180.0F;
    // Longer frame times are cut to this for movement, so a debugger breakpoint does not throw
    // the camera across the scene.
    static constexpr std::chrono::milliseconds kMaxFrameTime{100};

    // At the origin, looking down -Z, with a default render::Camera's field of view and near
    // plane.
    FlyCamera() = default;

    // Starts from camera's position, field of view and near plane, and looks where it looks. Any
    // roll is dropped, and a pitch beyond kMaxPitch is clamped to it.
    explicit FlyCamera(const render::Camera& camera);

    // Turns by input.look, changes the speed by input.speedSteps, then moves by input.move for
    // frameTime, which must not be negative.
    void update(const FlyCameraInput& input, std::chrono::nanoseconds frameTime);

    [[nodiscard]] const render::Camera& camera() const noexcept {
        return m_camera;
    }

    // Radians about world +Y, counterclockwise seen from above, so a positive yaw turns left.
    // Zero looks down -Z. Kept within -pi to pi.
    [[nodiscard]] float yaw() const noexcept {
        return m_yaw;
    }

    // Radians above the horizon, within -kMaxPitch to kMaxPitch.
    [[nodiscard]] float pitch() const noexcept {
        return m_pitch;
    }

    // Metres per second, within kMinSpeed to kMaxSpeed.
    [[nodiscard]] float speed() const noexcept {
        return m_speed;
    }

    // Radians per window size unit the mouse moves; greater than 0.
    [[nodiscard]] float sensitivity() const noexcept {
        return m_sensitivity;
    }

    // The setters below let a tool UI edit what update() otherwise steers. They keep the same
    // limits update() does: yaw wraps, and pitch and speed are clamped. Every value must be finite.

    // In world space, in metres.
    void setPosition(const glm::vec3& position);
    // Radians, as yaw() returns them; wrapped to -pi to pi.
    void setYaw(float yaw);
    // Radians, as pitch() returns them; clamped to -kMaxPitch to kMaxPitch.
    void setPitch(float pitch);
    // Radians, between 0 and pi, as render::Camera::verticalFieldOfView.
    void setVerticalFieldOfView(float verticalFieldOfView);
    // Metres per second; clamped to kMinSpeed to kMaxSpeed.
    void setSpeed(float speed);
    // Radians per window size unit; greater than 0.
    void setSensitivity(float sensitivity);

  private:
    void updateOrientation();

    render::Camera m_camera;
    float m_yaw = 0.0F;
    float m_pitch = 0.0F;
    float m_speed = kDefaultSpeed;
    float m_sensitivity = kDefaultSensitivity;
};

} // namespace real::editor

#endif // REAL_EDITOR_FLY_CAMERA_HPP
