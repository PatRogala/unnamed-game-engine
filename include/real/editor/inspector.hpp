#ifndef REAL_EDITOR_INSPECTOR_HPP
#define REAL_EDITOR_INSPECTOR_HPP

#include "real/editor/model_cache.hpp"
#include "real/editor/transform_components.hpp"
#include "real/scene/scene.hpp"

#include <glm/mat4x4.hpp>

namespace real::editor {

// The transform components the inspector shows, kept between frames. Turning past 180 degrees, or
// scaling an axis to nothing, gives a transform that decomposes into other components than were
// typed, so the fields would jump while being dragged. So, for as long as the inspector shows the
// same object and nothing else has changed its transform, it shows the components it last set.
class InspectedTransform {
  public:
    // The components to show for object, whose transform is transform: the ones edit() last gave
    // for it, if transform is still what edit() returned, otherwise transform decomposed.
    [[nodiscard]] TransformComponents components(scene::ObjectId object,
                                                 const glm::mat4& transform);

    // Remembers that object's components were edited to components, and returns the transform
    // they compose to, for the object to be given.
    [[nodiscard]] glm::mat4 edit(scene::ObjectId object, const TransformComponents& components);

  private:
    scene::ObjectId m_object = scene::kNoObject;
    glm::mat4 m_transform{1.0F};
    TransformComponents m_components;
};

// The Inspector panel, pinned to the window's left edge below the outliner: the selection's name
// and its transform as position, rotation and scale, as TransformComponents has them, then its
// model file, and why the model failed to load if it is not in models. Edits apply to scene at
// once. With no selection, it says so. Call it between the tool UI's beginFrame() and endFrame().
void showInspector(scene::Scene& scene, const ModelCache& models, scene::ObjectId selection,
                   InspectedTransform& inspected);

} // namespace real::editor

#endif // REAL_EDITOR_INSPECTOR_HPP
