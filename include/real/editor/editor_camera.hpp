#ifndef REAL_EDITOR_EDITOR_CAMERA_HPP
#define REAL_EDITOR_EDITOR_CAMERA_HPP

#include "real/editor/framing.hpp"
#include "real/render/camera.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <chrono>
#include <numbers>

namespace real::editor {

// What the person flying the camera (see "Fly camera" in CONTEXT.md) asks for in one frame. The
// application maps keys and the mouse to it; the editor camera never reads input devices itself.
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

// Steers a render::Camera through world space in the ways an editor's viewport does: flying with
// update(), orbiting the pivot with orbit(), panning with pan() and dollying with dolly() (see
// CONTEXT.md). Flying and orbiting turn the same yaw and pitch, so switching between them never
// makes the camera jump. It keeps yaw and pitch rather than
// accumulating rotations into a quaternion, so the camera never rolls, and it never looks past
// straight up or straight down.
//
//   real::editor::EditorCamera editorCamera{initialCamera, pivotDistance};
//   ...
//   editorCamera.update(input, frameTime);   // while flying
//   editorCamera.orbit(mouseDelta);          // while orbiting
//   editorCamera.pan(mouseDelta, windowHeight); // while panning
//   editorCamera.dolly(wheelDelta);          // when the wheel dollies
//   frame.camera = editorCamera.camera();
class EditorCamera {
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
    static constexpr float kDefaultPivotDistance = 10.0F; // metres
    static constexpr float kMinPivotDistance = 0.1F;      // metres
    static constexpr float kMaxPivotDistance = 1000.0F;   // metres
    // A dolly step divides or multiplies the pivot distance by it, as a speed step does the speed.
    static constexpr float kDollyStepFactor = kSpeedStepFactor;

    // At the origin, looking down -Z, with a default render::Camera's field of view and near
    // plane, and the pivot kDefaultPivotDistance ahead.
    EditorCamera() = default;

    // Starts from camera's position, field of view, near plane and exposure, and looks where it
    // looks. Any roll is dropped, and a pitch beyond kMaxPitch is clamped to it. The pivot lies
    // pivotDistance metres ahead, which must be finite and greater than 0 and is clamped to
    // kMinPivotDistance to kMaxPivotDistance.
    explicit EditorCamera(const render::Camera& camera,
                          float pivotDistance = kDefaultPivotDistance);

    // Turns by input.look, changes the speed by input.speedSteps, then moves by input.move for
    // frameTime, which must not be negative.
    void update(const FlyCameraInput& input, std::chrono::nanoseconds frameTime);

    // Orbits the pivot by look, how far the mouse moved in window size units as
    // FlyCameraInput::look has it: turns as flying would, with the same sensitivity and pitch
    // limit, then places the camera pivotDistance() behind the pivot, so the pivot stays where it
    // was and the camera keeps looking at it.
    void orbit(const glm::vec2& look);

    // Pans by delta, how far the mouse moved in window size units as FlyCameraInput::look has it,
    // in a window windowHeight window size units tall, which must be greater than 0. The camera
    // slides along its own right and up axes, opposite to the mouse, so a point pivotDistance()
    // in front of it stays under the cursor. It keeps where it looks and the pivot distance, so
    // the pivot slides with it. The sensitivity plays no part.
    void pan(const glm::vec2& delta, float windowHeight);

    // Dollies by steps, wheel notches as FlyCameraInput::speedSteps has them: each positive step
    // divides the pivot distance by kDollyStepFactor, and each negative one multiplies it, within
    // kMinPivotDistance to kMaxPivotDistance. The camera moves along where it looks so the pivot
    // stays where it was; at kMinPivotDistance it stops rather than passing the pivot.
    void dolly(float steps);

    // Frames what framing was worked out for: moves the camera along where it looks, without
    // turning it, so that the pivot is framing.pivot, framing.pivotDistance away, clamped to
    // kMinPivotDistance to kMaxPivotDistance. framing's values must be finite.
    void frame(const Framing& framing);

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

    // Metres from the camera to the pivot, within kMinPivotDistance to kMaxPivotDistance.
    [[nodiscard]] float pivotDistance() const noexcept {
        return m_pivotDistance;
    }

    // The point in world space pivotDistance() straight ahead of the camera.
    [[nodiscard]] glm::vec3 pivot() const noexcept;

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
    // Metres; clamped to kMinPivotDistance to kMaxPivotDistance. The camera stays where it is, so
    // the pivot moves along where it looks.
    void setPivotDistance(float pivotDistance);
    // EV100, as render::Camera::ev100. Nothing the camera does by itself changes it.
    void setExposure(float ev100);

  private:
    // Turns yaw and pitch by look, as FlyCameraInput::look has it.
    void turn(const glm::vec2& look);
    void updateOrientation();

    render::Camera m_camera;
    float m_yaw = 0.0F;
    float m_pitch = 0.0F;
    float m_speed = kDefaultSpeed;
    float m_sensitivity = kDefaultSensitivity;
    float m_pivotDistance = kDefaultPivotDistance;
};

} // namespace real::editor

#endif // REAL_EDITOR_EDITOR_CAMERA_HPP
