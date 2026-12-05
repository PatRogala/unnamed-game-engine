#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/scalar_constants.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <bit>

// Each test pins one of the conventions in docs/math-conventions.md. They call GLM's unsuffixed
// functions (perspective, lookAt, ortho), which follow the GLM_FORCE_* compile definitions of
// real::engine, so changing those definitions makes these tests fail.

static_assert(GLM_CONFIG_CLIP_CONTROL == GLM_CLIP_CONTROL_RH_ZO,
              "the engine is right-handed with a [0, 1] depth range; see "
              "docs/adr/0006-math-conventions.md");

namespace {

constexpr double kTolerance = 1e-5;

constexpr glm::vec3 kXAxis{1.0F, 0.0F, 0.0F};
constexpr glm::vec3 kYAxis{0.0F, 1.0F, 0.0F};
constexpr glm::vec3 kZAxis{0.0F, 0.0F, 1.0F};

constexpr float kNear = 0.1F;
constexpr float kFar = 100.0F;

// Catch2's floating-point matchers compare doubles.
void requireNear(float actual, float expected) {
    REQUIRE_THAT(static_cast<double>(actual),
                 Catch::Matchers::WithinAbs(static_cast<double>(expected), kTolerance));
}

void requireNear(const glm::vec3& actual, const glm::vec3& expected) {
    requireNear(actual.x, expected.x);
    requireNear(actual.y, expected.y);
    requireNear(actual.z, expected.z);
}

void requireNear(const glm::mat4& actual, const glm::mat4& expected) {
    for (glm::mat4::length_type column = 0; column < glm::mat4::length(); ++column) {
        for (glm::vec4::length_type row = 0; row < glm::vec4::length(); ++row) {
            requireNear(actual[column][row], expected[column][row]);
        }
    }
}

glm::vec3 transformPoint(const glm::mat4& matrix, const glm::vec3& point) {
    return glm::vec3{matrix * glm::vec4{point, 1.0F}};
}

glm::vec4 toClipSpace(const glm::mat4& projection, const glm::vec3& viewSpacePoint) {
    return projection * glm::vec4{viewSpacePoint, 1.0F};
}

glm::vec3 toNdc(const glm::mat4& projection, const glm::vec3& viewSpacePoint) {
    const glm::vec4 clip = toClipSpace(projection, viewSpacePoint);
    return glm::vec3{clip} / clip.w;
}

glm::mat4 standardPerspective() {
    return glm::perspective(glm::radians(60.0F), 16.0F / 9.0F, kNear, kFar);
}

} // namespace

TEST_CASE("the coordinate system is right-handed", "[math][conventions]") {
    requireNear(glm::cross(kXAxis, kYAxis), kZAxis);
}

TEST_CASE("a positive rotation angle turns counterclockwise looking down the axis",
          "[math][conventions]") {
    const float angle = glm::radians(90.0F);

    const glm::quat rotation = glm::angleAxis(angle, kZAxis);
    const glm::mat4 rotationMatrix = glm::rotate(glm::mat4{1.0F}, angle, kZAxis);

    // Looking from +Z toward the origin, +X turns onto +Y.
    const glm::vec3 byQuaternion = rotation * kXAxis;
    requireNear(byQuaternion, kYAxis);
    requireNear(glm::vec3{rotationMatrix * glm::vec4{kXAxis, 0.0F}}, byQuaternion);
    requireNear(glm::vec3{glm::mat4_cast(rotation) * glm::vec4{kXAxis, 0.0F}}, byQuaternion);
}

TEST_CASE("a camera with no rotation looks down -Z with +Y up", "[math][conventions]") {
    const glm::mat4 view = glm::lookAt(glm::vec3{0.0F}, -kZAxis, kYAxis);

    requireNear(view, glm::mat4{1.0F});
}

TEST_CASE("view space puts what the camera looks at on its -Z axis", "[math][conventions]") {
    const glm::vec3 eye{0.0F, 0.0F, 5.0F};
    const glm::mat4 view = glm::lookAt(eye, glm::vec3{0.0F}, kYAxis);

    requireNear(transformPoint(view, glm::vec3{0.0F}), glm::vec3{0.0F, 0.0F, -5.0F});
    // The camera's right is +X in view space.
    requireNear(transformPoint(view, kXAxis), glm::vec3{1.0F, 0.0F, -5.0F});
}

TEST_CASE("a perspective projection maps depth from near to far onto [0, 1]",
          "[math][conventions]") {
    const glm::mat4 projection = standardPerspective();

    requireNear(toNdc(projection, glm::vec3{0.0F, 0.0F, -kNear}).z, 0.0F);
    requireNear(toNdc(projection, glm::vec3{0.0F, 0.0F, -kFar}).z, 1.0F);
}

TEST_CASE("a perspective projection keeps view-space right and up as NDC +x and +y",
          "[math][conventions]") {
    const glm::mat4 projection = standardPerspective();
    const glm::vec3 inFront{0.0F, 0.0F, -10.0F};

    // A positive w means the point is in front of the camera and survives clipping.
    CHECK(toClipSpace(projection, inFront).w > 0.0F);
    CHECK(toClipSpace(projection, -inFront).w < 0.0F);

    CHECK(toNdc(projection, inFront + kXAxis).x > 0.0F);
    CHECK(toNdc(projection, inFront + kYAxis).y > 0.0F);
}

TEST_CASE("an orthographic projection maps depth from near to far onto [0, 1]",
          "[math][conventions]") {
    const glm::mat4 projection = glm::ortho(-1.0F, 1.0F, -1.0F, 1.0F, kNear, kFar);

    requireNear(toNdc(projection, glm::vec3{0.0F, 0.0F, -kNear}).z, 0.0F);
    requireNear(toNdc(projection, glm::vec3{0.0F, 0.0F, -kFar}).z, 1.0F);
}

TEST_CASE("projection functions take the field of view in radians", "[math][conventions]") {
    requireNear(glm::radians(180.0F), glm::pi<float>());

    // With a vertical field of view of 90 degrees, tan(fov / 2) = 1, so the y scale is 1.
    const glm::mat4 projection = glm::perspective(glm::pi<float>() / 2.0F, 1.0F, kNear, kFar);
    requireNear(projection[1][1], 1.0F);
}

TEST_CASE("matrices are column-major and indexed as m[column][row]", "[math][conventions]") {
    const glm::mat4 translation = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, 2.0F, 3.0F});

    // The translation is the fourth column.
    requireNear(glm::vec3{translation[3]}, glm::vec3{1.0F, 2.0F, 3.0F});
    requireNear(translation[3][0], 1.0F);

    // In memory, each column is contiguous: the translation is elements 12 to 14.
    static_assert(sizeof(glm::mat4) == sizeof(std::array<float, 16>));
    const auto elements = std::bit_cast<std::array<float, 16>>(translation);
    requireNear(std::get<12>(elements), 1.0F);
    requireNear(std::get<13>(elements), 2.0F);
    requireNear(std::get<14>(elements), 3.0F);
}

TEST_CASE("T * R * S applies scale, then rotation, then translation", "[math][conventions]") {
    const glm::vec3 offset{10.0F, 0.0F, 0.0F};
    const float angle = glm::radians(90.0F);
    const glm::vec3 factors{2.0F};

    const glm::mat4 translation = glm::translate(glm::mat4{1.0F}, offset);
    const glm::mat4 rotation = glm::rotate(glm::mat4{1.0F}, angle, kZAxis);
    const glm::mat4 scale = glm::scale(glm::mat4{1.0F}, factors);
    const glm::mat4 model = translation * rotation * scale;

    // Scaled to (2, 0, 0), rotated to (0, 2, 0), then moved to (10, 2, 0).
    requireNear(transformPoint(model, kXAxis), glm::vec3{10.0F, 2.0F, 0.0F});

    // GLM's transform functions multiply on the right, so a chain of calls reads outside-in
    // and builds the same matrix.
    const glm::mat4 chained =
        glm::scale(glm::rotate(glm::translate(glm::mat4{1.0F}, offset), angle, kZAxis), factors);
    requireNear(chained, model);
}

TEST_CASE("a quaternion is constructed as (w, x, y, z) but stored as x, y, z, w",
          "[math][conventions]") {
    // Only the identity leaves a vector unchanged, so the leading 1 must be w.
    const glm::quat identity{1.0F, 0.0F, 0.0F, 0.0F};
    requireNear(identity * kXAxis, kXAxis);

    // Under MSVC extensions GLM declares the components inside a union, so they are read
    // through a copy of the bytes instead of by name.
    static_assert(sizeof(glm::quat) == sizeof(std::array<float, 4>));
    const auto components = std::bit_cast<std::array<float, 4>>(identity);
    requireNear(std::get<0>(components), 0.0F);
    requireNear(std::get<3>(components), 1.0F);
}
