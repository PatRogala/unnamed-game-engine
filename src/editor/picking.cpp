#include "real/editor/picking.hpp"

#include <glm/common.hpp>

namespace real::editor {

std::optional<glm::ivec2> pixelAt(glm::vec2 position, glm::ivec2 windowSize,
                                  glm::ivec2 pixelSize) noexcept {
    if (windowSize.x <= 0 || windowSize.y <= 0) {
        return std::nullopt;
    }
    const glm::vec2 pixelsPerUnit = glm::vec2{pixelSize} / glm::vec2{windowSize};
    return glm::ivec2{glm::floor(position * pixelsPerUnit)};
}

scene::ObjectId pickedSelection(const scene::Scene& scene, std::uint32_t pickedObject) {
    const auto id = static_cast<scene::ObjectId>(pickedObject);
    return scene.find(id) != nullptr ? id : scene::kNoObject;
}

} // namespace real::editor
