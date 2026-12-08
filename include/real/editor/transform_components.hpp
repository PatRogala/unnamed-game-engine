#ifndef REAL_EDITOR_TRANSFORM_COMPONENTS_HPP
#define REAL_EDITOR_TRANSFORM_COMPONENTS_HPP

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace real::editor {

// A transform as a person reads and types it in the inspector: it scales by scale, then rotates by
// rotation, then moves by position.
struct TransformComponents {
    // In metres.
    glm::vec3 position{0.0F, 0.0F, 0.0F};
    // In degrees, about the world's axes, in the order x, y, z: rotation.x about +X is applied
    // first, then rotation.y about +Y, then rotation.z about +Z. A positive angle turns
    // counterclockwise looking down its axis (docs/math-conventions.md).
    glm::vec3 rotation{0.0F, 0.0F, 0.0F};
    // Along the model's own axes, before it is rotated. A negative component mirrors it.
    glm::vec3 scale{1.0F, 1.0F, 1.0F};

    bool operator==(const TransformComponents&) const = default;
};

// The transform that scales, rotates and moves as components says.
[[nodiscard]] glm::mat4 composeTransform(const TransformComponents& components);

// Components that compose back to transform, which must scale, rotate and move, as
// composeTransform()'s do, and not shear or project. Many rotations name the same turn; the one
// given has x and z between -180 and 180 degrees and y between -90 and 90. A transform that
// mirrors gets a negative scale along X. One that scales an axis to nothing has no rotation left
// to find, so it gets none.
[[nodiscard]] TransformComponents decomposeTransform(const glm::mat4& transform);

} // namespace real::editor

#endif // REAL_EDITOR_TRANSFORM_COMPONENTS_HPP
