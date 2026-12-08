#include "real/editor/model_cache.hpp"

#include "real/assert.hpp"
#include "real/asset/error.hpp"
#include "real/asset/image.hpp"
#include "real/io/utf8_path.hpp"
#include "real/log.hpp"
#include "real/scene/scene.hpp"

#include <glm/common.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace real::editor {

namespace {

// The two vertex types are copied field by field. A field added to one of them changes its size,
// which stops the build here until the copy below handles it
// (docs/adr/0023-fastgltf-and-the-asset-subsystem.md).
static_assert(sizeof(asset::Vertex) == sizeof(render::Vertex));

render::Vertex toRenderVertex(const asset::Vertex& vertex) {
    return {.position = vertex.position,
            .normal = vertex.normal,
            .uv = vertex.uv,
            .tangent = vertex.tangent};
}

Error restate(asset::Error error) {
    switch (error) {
    case asset::Error::SourceMissing:
        return Error::ModelMissing;
    case asset::Error::SourceUnreadable:
    case asset::Error::ResourceUnreadable:
        return Error::ModelUnreadable;
    case asset::Error::InvalidImage:
    case asset::Error::InvalidModel:
    case asset::Error::InvalidGeometry:
        return Error::InvalidModel;
    }
    REAL_UNREACHABLE();
}

std::expected<GpuModel, Error> uploadModel(render::Renderer& renderer, const asset::Model& model) {
    GpuModel gpu;
    gpu.meshes.reserve(model.meshes.size());
    std::vector<render::Vertex> vertices;
    for (const asset::Mesh& mesh : model.meshes) {
        if (mesh.indices.empty()) {
            gpu.meshes.emplace_back();
            continue;
        }
        vertices.resize(mesh.vertices.size());
        std::ranges::transform(mesh.vertices, vertices.begin(), toRenderVertex);
        auto created = renderer.createMesh(vertices, mesh.indices);
        if (!created) {
            REAL_LOG_ERROR(Editor, "could not create a mesh of the model: {}",
                           render::toString(created.error()));
            return std::unexpected{Error::GpuResourceFailed};
        }
        gpu.meshes.emplace_back(std::move(*created));
    }

    gpu.textures.reserve(model.images.size());
    std::vector<std::span<const std::byte>> mips;
    for (const asset::Image& image : model.images) {
        mips.clear();
        for (const asset::MipLevel& level : image.mips) {
            mips.emplace_back(level.pixels);
        }
        const render::ColorEncoding encoding = image.encoding == asset::ColorEncoding::Srgb
                                                   ? render::ColorEncoding::Srgb
                                                   : render::ColorEncoding::Linear;
        auto created =
            renderer.createTexture({.size = image.size, .mips = mips, .encoding = encoding});
        if (!created) {
            REAL_LOG_ERROR(Editor, "could not create a texture of the model: {}",
                           render::toString(created.error()));
            return std::unexpected{Error::GpuResourceFailed};
        }
        gpu.textures.push_back(std::move(*created));
    }
    return gpu;
}

std::optional<Bounds> modelBounds(const asset::Model& model) {
    std::vector<PlacedBox> boxes;
    boxes.reserve(model.placements.size());
    for (const asset::Placement& placement : model.placements) {
        const asset::Mesh& mesh = model.meshes.at(placement.mesh);
        if (mesh.indices.empty()) {
            continue;
        }
        constexpr float kInfinity = std::numeric_limits<float>::infinity();
        Bounds box{.min = glm::vec3{kInfinity}, .max = glm::vec3{-kInfinity}};
        for (const asset::Vertex& vertex : mesh.vertices) {
            box.min = glm::min(box.min, vertex.position);
            box.max = glm::max(box.max, vertex.position);
        }
        boxes.push_back({.box = box, .transform = placement.transform});
    }
    if (boxes.empty()) {
        return std::nullopt;
    }
    return boundsOf(boxes);
}

// The two subsystems name the same alpha modes, each with its own enum, as neither depends on the
// other.
render::AlphaMode alphaModeOf(asset::AlphaMode mode) {
    switch (mode) {
    case asset::AlphaMode::Opaque:
        return render::AlphaMode::Opaque;
    case asset::AlphaMode::Cutout:
        return render::AlphaMode::Cutout;
    case asset::AlphaMode::Transparent:
        return render::AlphaMode::Transparent;
    }
    REAL_UNREACHABLE();
}

} // namespace

std::expected<CachedModel, Error> loadCachedModel(render::Renderer& renderer,
                                                  const std::filesystem::path& path) {
    auto model = asset::loadModel(path);
    if (!model) {
        REAL_LOG_ERROR(Editor, "could not load the model '{}': {}", io::toUtf8(path),
                       asset::toString(model.error()));
        return std::unexpected{restate(model.error())};
    }
    const std::optional<Bounds> bounds = modelBounds(*model);
    if (!bounds) {
        REAL_LOG_ERROR(Editor, "the model '{}' has nothing to draw", io::toUtf8(path));
        return std::unexpected{Error::NothingToDraw};
    }
    auto gpu = uploadModel(renderer, *model);
    if (!gpu) {
        return std::unexpected{gpu.error()};
    }
    REAL_LOG_INFO(Editor, "loaded the model '{}': {} meshes, {} placements, {} images",
                  io::toUtf8(path), model->meshes.size(), model->placements.size(),
                  model->images.size());
    return CachedModel{.model = std::move(*model), .gpu = std::move(*gpu), .bounds = *bounds};
}

// The material's values mean the same in both subsystems, so they are used as given.
void appendModelDrawables(const CachedModel& model, const glm::mat4& worldFromModel,
                          std::vector<render::Drawable>& drawables) {
    const auto texture = [&model](const std::optional<std::size_t>& image) {
        return image ? &model.gpu.textures.at(*image) : nullptr;
    };
    for (const asset::Placement& placement : model.model.placements) {
        const std::optional<render::Mesh>& mesh = model.gpu.meshes.at(placement.mesh);
        const asset::Material& material =
            model.model.materials.at(model.model.meshes.at(placement.mesh).material);
        drawables.push_back(
            {.mesh = mesh ? &*mesh : nullptr,
             .material = {.baseColor = material.baseColor,
                          .baseColorTexture = texture(material.baseColorImage),
                          .metallic = material.metallic,
                          .roughness = material.roughness,
                          .metallicRoughnessTexture = texture(material.metallicRoughnessImage),
                          .emissive = material.emissive,
                          .emissiveTexture = texture(material.emissiveImage),
                          .occlusionTexture = texture(material.occlusionImage),
                          .occlusionStrength = material.occlusionStrength,
                          .normalTexture = texture(material.normalImage),
                          .normalScale = material.normalScale,
                          .alphaMode = alphaModeOf(material.alphaMode),
                          .alphaCutoff = material.alphaCutoff,
                          .doubleSided = material.doubleSided},
             .transform = worldFromModel * placement.transform});
    }
}

std::filesystem::path modelCacheKey(const std::filesystem::path& path) {
    std::error_code error;
    // weakly_canonical() leaves a relative path relative when none of it exists, so it is given an
    // absolute one, whose root always exists.
    const std::filesystem::path absolute = std::filesystem::absolute(path, error);
    if (error) {
        return path;
    }
    std::filesystem::path key = std::filesystem::weakly_canonical(absolute, error);
    if (error) {
        return absolute.lexically_normal();
    }
    return key;
}

ModelCache::ModelCache(Loader loader) : m_loader{std::move(loader)} {
    REAL_ASSERT(m_loader, "a model cache needs a loader");
}

std::expected<std::reference_wrapper<const CachedModel>, Error>
ModelCache::load(const std::filesystem::path& path) {
    std::filesystem::path key = modelCacheKey(path);
    auto found = m_models.find(key);
    if (found == m_models.end()) {
        auto loaded = m_loader(path);
        if (!loaded) {
            m_failures.insert_or_assign(path,
                                        Failure{.key = std::move(key), .error = loaded.error()});
            return std::unexpected{loaded.error()};
        }
        found = m_models.emplace(key, std::move(*loaded)).first;
    }
    std::erase_if(m_failures, [&key](const auto& failed) { return failed.second.key == key; });
    m_keys.try_emplace(path, std::move(key));
    return std::cref(found->second);
}

const CachedModel* ModelCache::find(const std::filesystem::path& path) const {
    const auto key = m_keys.find(path);
    if (key == m_keys.end()) {
        return nullptr;
    }
    const auto found = m_models.find(key->second);
    return found != m_models.end() ? &found->second : nullptr;
}

std::optional<Error> ModelCache::failure(const std::filesystem::path& path) const {
    const auto found = m_failures.find(path);
    if (found == m_failures.end()) {
        return std::nullopt;
    }
    return found->second.error;
}

std::optional<std::string> loadSceneModels(const scene::Scene& scene, ModelCache& models) {
    std::vector<std::filesystem::path> tried;
    std::string message;
    for (const scene::SceneObject& object : scene.objects()) {
        if (std::ranges::contains(tried, object.model)) {
            continue;
        }
        tried.push_back(object.model);
        if (const auto model = models.load(object.model); !model) {
            message +=
                std::format("\n'{}': {}.", io::toUtf8(object.model), toString(model.error()));
        }
    }
    if (message.empty()) {
        return std::nullopt;
    }
    return "Objects whose model could not be loaded are kept, but not drawn:" + message;
}

void sceneDrawables(const scene::Scene& scene, const ModelCache& models, scene::ObjectId selection,
                    std::vector<render::Drawable>& drawables) {
    drawables.clear();
    for (const scene::SceneObject& object : scene.objects()) {
        if (const CachedModel* model = models.find(object.model)) {
            const std::size_t first = drawables.size();
            appendModelDrawables(*model, object.transform, drawables);
            for (render::Drawable& drawable : std::span{drawables}.subspan(first)) {
                drawable.objectId = static_cast<std::uint32_t>(object.id);
                drawable.selected = object.id == selection;
            }
        }
    }
}

std::optional<Bounds> sceneBounds(const scene::Scene& scene, const ModelCache& models) {
    std::vector<PlacedBox> boxes;
    for (const scene::SceneObject& object : scene.objects()) {
        if (const CachedModel* model = models.find(object.model)) {
            boxes.push_back({.box = model->bounds, .transform = object.transform});
        }
    }
    if (boxes.empty()) {
        return std::nullopt;
    }
    return boundsOf(boxes);
}

} // namespace real::editor
