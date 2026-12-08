#ifndef REAL_EDITOR_MODEL_CACHE_HPP
#define REAL_EDITOR_MODEL_CACHE_HPP

#include "real/asset/model.hpp"
#include "real/editor/error.hpp"
#include "real/editor/framing.hpp"
#include "real/render/renderer.hpp"
#include "real/scene/scene.hpp"

#include <glm/mat4x4.hpp>

#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>

namespace real::editor {

// A model's meshes and textures on the GPU. They must be destroyed before the renderer that made
// them. Moving a GpuModel keeps drawables pointing at them.
struct GpuModel {
    // One for each of the model's meshes, in the same order. Empty for a mesh without triangles,
    // which the renderer cannot hold.
    std::vector<std::optional<render::Mesh>> meshes;
    // One for each of the model's images, in the same order.
    std::vector<render::Texture> textures;
};

// A model loaded from its file, its meshes and textures on the GPU, and its bounds in its own
// space: those of the vertices of every mesh a placement places.
struct CachedModel {
    asset::Model model;
    GpuModel gpu;
    Bounds bounds;
};

// Loads the model at path and creates its meshes and its images' textures with renderer. Fails,
// logging why, if the model cannot be loaded (ModelMissing, ModelUnreadable or InvalidModel), if
// no placement places a mesh with triangles, so that there is nothing to see (NothingToDraw), or if
// a mesh or texture cannot be created (GpuResourceFailed).
[[nodiscard]] std::expected<CachedModel, Error> loadCachedModel(render::Renderer& renderer,
                                                                const std::filesystem::path& path);

// Adds one drawable for each of the model's placements to the end of drawables, drawing its mesh
// with its material where worldFromModel and the placement put it. The drawables borrow the
// model's meshes and textures.
void appendModelDrawables(const CachedModel& model, const glm::mat4& worldFromModel,
                          std::vector<render::Drawable>& drawables);

// The models the editor shows, each loaded once and kept, keyed by the file path a scene object
// names, as given (docs/adr/0031-editing-scenes.md). Objects that show the same file share its
// model. A model stays cached when no object shows it any more. Must be destroyed before the
// renderer its models were created with.
class ModelCache {
  public:
    // How a model missing from the cache is loaded: loadCachedModel() with the editor's renderer,
    // or, in tests, something that needs no GPU.
    using Loader = std::function<std::expected<CachedModel, Error>(const std::filesystem::path&)>;

    explicit ModelCache(Loader loader);

    // The model at path, loaded with the loader the first time it is asked for and taken from the
    // cache after that. A failed load is not cached, so asking again tries again. Valid as long as
    // the cache.
    [[nodiscard]] std::expected<std::reference_wrapper<const CachedModel>, Error>
    load(const std::filesystem::path& path);

    // The model at path if it has been loaded, otherwise nullptr. Never loads. Valid as long as the
    // cache.
    [[nodiscard]] const CachedModel* find(const std::filesystem::path& path) const;

  private:
    Loader m_loader;
    // Elements of an unordered_map stay where they are as others are added, so the drawables and
    // references handed out stay valid.
    std::unordered_map<std::filesystem::path, CachedModel> m_models;
};

// Replaces drawables with the scene's: one for each placed mesh of each object, in the scene's
// order, with the object's transform times the mesh's placement within the model, the object's ID
// as its object ID, for picking, and marked as selected if the object is the selection, for its
// outline. An object whose model is not in the cache adds none. The drawables borrow the cache's
// meshes and textures.
void sceneDrawables(const scene::Scene& scene, const ModelCache& models, scene::ObjectId selection,
                    std::vector<render::Drawable>& drawables);

// The bounds in world space of every object whose model is in the cache, each model's bounds
// placed by its object's transform. Nothing if there is no such object.
[[nodiscard]] std::optional<Bounds> sceneBounds(const scene::Scene& scene,
                                                const ModelCache& models);

} // namespace real::editor

#endif // REAL_EDITOR_MODEL_CACHE_HPP
