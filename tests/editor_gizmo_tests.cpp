#include "real/editor/gizmo.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/key.hpp"
#include "real/render/camera.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <initializer_list>
#include <optional>

using real::editor::gizmoClipFromView;
using real::editor::GizmoOperation;
using real::editor::gizmoOperationShortcut;
using real::editor::gizmoSnap;
using real::platform::InputState;
using real::platform::Key;

namespace {

// Where a world point lands in a window of pixelSize through clipFromView and the camera's view.
glm::vec2 pixelOf(const glm::mat4& clipFromView, const real::render::Camera& camera,
                  glm::vec3 world, glm::vec2 pixelSize) {
    const glm::vec4 clip =
        clipFromView * real::render::viewFromWorld(camera) * glm::vec4{world, 1.0F};
    const glm::vec2 ndc = glm::vec2{clip.x, clip.y} / clip.w;
    return {((ndc.x * 0.5F) + 0.5F) * pixelSize.x, (0.5F - (ndc.y * 0.5F)) * pixelSize.y};
}

// A frame in which held were already held and pressed were pressed.
InputState keysInput(std::initializer_list<Key> held, std::initializer_list<Key> pressed) {
    InputState input;
    for (const Key key : held) {
        input.keyDown(key);
    }
    input.beginFrame();
    for (const Key key : pressed) {
        input.keyDown(key);
    }
    return input;
}

} // namespace

TEST_CASE("gizmo: a world point lands on the same pixel through the gizmo's projection as "
          "through the camera's",
          "[editor][gizmo]") {
    const glm::vec2 pixelSize{1920.0F, 1080.0F};
    const float aspectRatio = pixelSize.x / pixelSize.y;
    const real::render::Camera camera{
        .position = {3.0F, 2.0F, 5.0F},
        .orientation = glm::quatLookAt(glm::normalize(glm::vec3{-0.5F, -0.3F, -1.0F}),
                                       glm::vec3{0.0F, 1.0F, 0.0F}),
        .verticalFieldOfView = 0.9F,
        .nearPlane = 0.01F};
    const glm::mat4 cameraProjection = real::render::clipFromView(camera, aspectRatio);
    const glm::mat4 gizmoProjection = gizmoClipFromView(camera, aspectRatio);

    for (const glm::vec3 world :
         {glm::vec3{0.0F}, glm::vec3{2.5F, 1.5F, 4.0F}, glm::vec3{-1.0F, 0.5F, -3.0F},
          glm::vec3{-40.0F, -20.0F, -90.0F}, glm::vec3{-500.0F, 100.0F, -1000.0F}}) {
        const glm::vec2 throughCamera = pixelOf(cameraProjection, camera, world, pixelSize);
        const glm::vec2 throughGizmo = pixelOf(gizmoProjection, camera, world, pixelSize);
        CHECK(throughGizmo.x == Catch::Approx(throughCamera.x).margin(1e-2));
        CHECK(throughGizmo.y == Catch::Approx(throughCamera.y).margin(1e-2));
    }
}

TEST_CASE("gizmo: its projection is not reversed-Z", "[editor][gizmo]") {
    // ImGuizmo tells a reversed projection from an ordinary one by the depth of points further
    // away, so depth must grow with distance and stay between 0 and 1 up to the far plane.
    const real::render::Camera camera{.nearPlane = 0.1F};
    const glm::mat4 projection = gizmoClipFromView(camera, 1.5F);
    const auto depthAt = [&projection](float distance) {
        const glm::vec4 clip = projection * glm::vec4{0.0F, 0.0F, -distance, 1.0F};
        return clip.z / clip.w;
    };

    CHECK(depthAt(camera.nearPlane) == Catch::Approx(0.0F).margin(1e-6));
    CHECK(depthAt(1.0F) > depthAt(camera.nearPlane));
    CHECK(depthAt(1000.0F) > depthAt(1.0F));
    CHECK(depthAt(1000.0F) < 1.0F);
}

TEST_CASE("gizmo: W, E and R choose move, rotate and scale", "[editor][gizmo]") {
    CHECK(gizmoOperationShortcut(keysInput({}, {Key::W}), true) == GizmoOperation::Move);
    CHECK(gizmoOperationShortcut(keysInput({}, {Key::E}), true) == GizmoOperation::Rotate);
    CHECK(gizmoOperationShortcut(keysInput({}, {Key::R}), true) == GizmoOperation::Scale);
    SECTION("moving wins over rotating, and rotating over scaling") {
        CHECK(gizmoOperationShortcut(keysInput({}, {Key::W, Key::E, Key::R}), true) ==
              GizmoOperation::Move);
        CHECK(gizmoOperationShortcut(keysInput({}, {Key::E, Key::R}), true) ==
              GizmoOperation::Rotate);
    }
}

TEST_CASE("gizmo: no operation is chosen without a fresh press of its key alone",
          "[editor][gizmo]") {
    SECTION("while shortcuts do not apply, such as while typing into the tool UI") {
        CHECK_FALSE(gizmoOperationShortcut(keysInput({}, {Key::W}), false).has_value());
        CHECK_FALSE(gizmoOperationShortcut(keysInput({}, {Key::E}), false).has_value());
        CHECK_FALSE(gizmoOperationShortcut(keysInput({}, {Key::R}), false).has_value());
    }
    SECTION("for a key held from an earlier frame") {
        CHECK_FALSE(
            gizmoOperationShortcut(keysInput({Key::W, Key::E, Key::R}, {}), true).has_value());
    }
    SECTION("with Ctrl held, which snaps") {
        CHECK_FALSE(gizmoOperationShortcut(keysInput({Key::LeftCtrl}, {Key::W}), true).has_value());
        CHECK_FALSE(
            gizmoOperationShortcut(keysInput({Key::RightCtrl}, {Key::R}), true).has_value());
    }
    SECTION("for other keys") {
        CHECK_FALSE(gizmoOperationShortcut(keysInput({}, {Key::Q, Key::T}), true).has_value());
    }
}

TEST_CASE("gizmo: snapping steps by 0.25 m, 15 degrees and 0.1", "[editor][gizmo]") {
    CHECK(gizmoSnap(GizmoOperation::Move) == glm::vec3{0.25F});
    CHECK(gizmoSnap(GizmoOperation::Rotate) == glm::vec3{15.0F});
    CHECK(gizmoSnap(GizmoOperation::Scale) == glm::vec3{0.1F});
}
