#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

// These tests check that GLM builds with the project's compilers and settings and that its
// vector, matrix, and quaternion types work together. They do not test GLM's math in depth.

// Set by real::engine (see src/CMakeLists.txt); every file including GLM must agree on it.
static_assert(GLM_CONFIG_XYZW_ONLY, "GLM_FORCE_XYZW_ONLY must come from real::engine");

namespace {

constexpr double kTolerance = 1e-5;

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

} // namespace

TEST_CASE("a translation matrix moves points but not directions", "[math]") {
    const glm::mat4 translation = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, 2.0F, 3.0F});

    // w = 1 marks a point, w = 0 a direction.
    const glm::vec4 point = translation * glm::vec4{1.0F, 1.0F, 1.0F, 1.0F};
    const glm::vec4 direction = translation * glm::vec4{1.0F, 1.0F, 1.0F, 0.0F};

    requireNear(glm::vec3{point}, glm::vec3{2.0F, 3.0F, 4.0F});
    requireNear(glm::vec3{direction}, glm::vec3{1.0F, 1.0F, 1.0F});
}

TEST_CASE("a quaternion and a matrix for the same rotation agree", "[math]") {
    const glm::vec3 axis{0.0F, 0.0F, 1.0F};
    const float angle = glm::radians(90.0F);

    const glm::quat rotation = glm::angleAxis(angle, axis);
    const glm::mat4 rotationMatrix = glm::rotate(glm::mat4{1.0F}, angle, axis);

    const glm::vec3 xAxis{1.0F, 0.0F, 0.0F};
    const glm::vec3 byQuaternion = rotation * xAxis;
    const glm::vec3 byMatrix{rotationMatrix * glm::vec4{xAxis, 0.0F}};

    // A positive angle turns counterclockwise when looking down the axis: +X goes to +Y.
    requireNear(byQuaternion, glm::vec3{0.0F, 1.0F, 0.0F});
    requireNear(byMatrix, byQuaternion);
    requireNear(glm::vec3{glm::mat4_cast(rotation) * glm::vec4{xAxis, 0.0F}}, byQuaternion);
}
