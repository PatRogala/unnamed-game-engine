#ifndef REAL_EDITOR_PICKING_HPP
#define REAL_EDITOR_PICKING_HPP

#include "real/scene/scene.hpp"

#include <glm/vec2.hpp>

#include <cstdint>
#include <optional>

namespace real::editor {

// The pixel under a position in window size units, such as the mouse's, for picking it with
// render::FrameDesc::pick: the position times how many pixels the window has per unit of its
// window size along each axis, rounded down (see "window size" and "pixel size" in CONTEXT.md).
// Nothing for a window with no size, such as a minimized one.
[[nodiscard]] std::optional<glm::ivec2> pixelAt(glm::vec2 position, glm::ivec2 windowSize,
                                                glm::ivec2 pixelSize) noexcept;

// The selection a pick makes from render::FrameReport::pickedObject, which holds a scene object's
// ID: that object, or none where the pick found nothing, or where the object has been deleted in
// the frame or two the answer took (docs/adr/0031-editing-scenes.md).
[[nodiscard]] scene::ObjectId pickedSelection(const scene::Scene& scene,
                                              std::uint32_t pickedObject);

} // namespace real::editor

#endif // REAL_EDITOR_PICKING_HPP
