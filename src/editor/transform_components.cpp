#include "real/editor/transform_components.hpp"

#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include <cmath>

namespace real::editor {

glm::mat4 composeTransform(const TransformComponents& components) {
    // glm::quat's constructor from angles turns about X first, then Y, then Z, about fixed axes,
    // which is the order TransformComponents::rotation is in.
    const glm::quat rotation{glm::radians(components.rotation)};
    return glm::translate(glm::mat4{1.0F}, components.position) * glm::mat4_cast(rotation) *
           glm::scale(glm::mat4{1.0F}, components.scale);
}

namespace {

// The angles, in radians, about X, then Y, then Z, that rotation, a rotation without scale,
// turns by. y lies between -pi/2 and pi/2, x and z between -pi and pi.
//
// glm::eulerAngles() finds y with an arcsine, which loses about half the float's digits near a
// quarter turn, where x and z turn about the same axis and only their difference matters. This
// works out x first, then z from x, so that z makes up for whatever x was found, and y from a
// cosine that stays accurate there ("Extracting Euler Angles from a Rotation Matrix", Mike Day,
// Insomniac Games, 2014). With rotation = Rz * Ry * Rx, entry (row r, column c) is rotation[c][r].
glm::vec3 eulerAnglesOf(const glm::mat3& rotation) {
    const float x = std::atan2(rotation[1][2], rotation[2][2]);
    const float y = std::atan2(-rotation[0][2], std::hypot(rotation[0][0], rotation[0][1]));
    const float sinX = std::sin(x);
    const float cosX = std::cos(x);
    const float z = std::atan2((sinX * rotation[2][0]) - (cosX * rotation[1][0]),
                               (cosX * rotation[1][1]) - (sinX * rotation[2][1]));
    return {x, y, z};
}

} // namespace

TransformComponents decomposeTransform(const glm::mat4& transform) {
    // Each of the upper 3x3's columns is a model axis, rotated and stretched by its scale.
    glm::mat3 axes{transform};
    glm::vec3 scale{glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2])};
    if (glm::determinant(axes) < 0.0F) {
        scale.x = -scale.x;
    }

    const TransformComponents noRotation{
        .position = glm::vec3{transform[3]}, .rotation = glm::vec3{0.0F}, .scale = scale};
    // Below this, an axis is too short to tell which way it points.
    constexpr float kMinScale = 1e-6F;
    if (glm::abs(scale.x) < kMinScale || scale.y < kMinScale || scale.z < kMinScale) {
        return noRotation;
    }
    for (glm::length_t i = 0; i < 3; ++i) {
        axes[i] /= scale[i];
    }
    return {.position = noRotation.position,
            .rotation = glm::degrees(eulerAnglesOf(axes)),
            .scale = scale};
}

} // namespace real::editor
