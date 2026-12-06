#ifndef REAL_EDITOR_FRAMING_HPP
#define REAL_EDITOR_FRAMING_HPP

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <span>

namespace real::editor {

// An axis-aligned box: every point whose coordinates each lie between min's and max's. No
// coordinate of min is greater than max's.
struct Bounds {
    glm::vec3 min{0.0F, 0.0F, 0.0F};
    glm::vec3 max{0.0F, 0.0F, 0.0F};
};

// A box in its own local space, and the transform that places it, such as a mesh's bounds and
// where a model places the mesh.
struct PlacedBox {
    Bounds box;
    glm::mat4 transform{1.0F};
};

// The smallest axis-aligned box that holds every box once its transform has placed it, in the space
// the transforms map to. A rotated box's corners stick out of its own faces' planes, so its bounds
// are those of its eight placed corners. boxes must not be empty.
[[nodiscard]] Bounds boundsOf(std::span<const PlacedBox> boxes);

// Where to put an editor camera's pivot, and how far from it the camera stands, so that a box is
// in view (see "pivot" in CONTEXT.md).
struct Framing {
    // The box's centre.
    glm::vec3 pivot{0.0F, 0.0F, 0.0F};
    // In metres. 0 for a box with no extent; EditorCamera clamps it to its own range.
    float pivotDistance = 0.0F;
};

// Frames bounds for a camera with verticalFieldOfView, in radians between 0 and pi, and a view
// aspectRatio times as wide as it is tall, greater than 0: the pivot at the box's centre, and the
// distance at which the sphere around the box just touches the view's edges along its narrower
// angle. The sphere holds the box, so the box fits whichever way the camera looks at the pivot.
[[nodiscard]] Framing frameBounds(const Bounds& bounds, float verticalFieldOfView,
                                  float aspectRatio);

} // namespace real::editor

#endif // REAL_EDITOR_FRAMING_HPP
