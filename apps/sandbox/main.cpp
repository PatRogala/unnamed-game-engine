#include "real/assert.hpp"
#include "real/asset/error.hpp"
#include "real/asset/hdr_image.hpp"
#include "real/asset/image.hpp"
#include "real/asset/model.hpp"
#include "real/editor/editor_camera.hpp"
#include "real/editor/framing.hpp"
#include "real/editor/input_ownership.hpp"
#include "real/editor/light_direction.hpp"
#include "real/frame_clock.hpp"
#include "real/frame_stats.hpp"
#include "real/log.hpp"
#include "real/platform/event.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/key.hpp"
#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"
#include "real/render/renderer.hpp"
#include "real/tool_ui/context.hpp"

#include <glm/common.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iterator>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include <imgui.h>

namespace {

// A mesh's vertices and indices and the base colour it is drawn in, before the mesh is created.
struct ColouredMesh {
    std::vector<real::render::Vertex> vertices;
    std::vector<std::uint32_t> indices;
    glm::vec4 baseColor{1.0F, 1.0F, 1.0F, 1.0F};
};

// Adds a square to mesh as four corners and two triangles: centred on centre, spanned by the
// half-edges across and up. across x up is the side it is seen from and its normal: the corners
// run counterclockwise seen from there, so the square is a front face only from that side.
void addSquare(ColouredMesh& mesh, glm::vec3 centre, glm::vec3 across, glm::vec3 up) {
    const glm::vec3 normal = glm::normalize(glm::cross(across, up));
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    // The texture's top left on the top left corner, as the square is seen.
    mesh.vertices.insert(
        mesh.vertices.end(),
        {{.position = centre - across - up, .normal = normal, .uv = {0.0F, 1.0F}},
         {.position = centre + across - up, .normal = normal, .uv = {1.0F, 1.0F}},
         {.position = centre + across + up, .normal = normal, .uv = {1.0F, 0.0F}},
         {.position = centre - across + up, .normal = normal, .uv = {0.0F, 0.0F}}});
    mesh.indices.insert(mesh.indices.end(),
                        {first, first + 1, first + 2, first, first + 2, first + 3});
}

// One face of a cube: a mesh holding a single square, drawn in the given colour.
ColouredMesh cubeFace(glm::vec3 centre, glm::vec3 across, glm::vec3 up, glm::vec4 color) {
    ColouredMesh face;
    face.baseColor = color;
    addSquare(face, centre, across, up);
    return face;
}

// A cube one metre across, centred on its local origin, as one mesh per face, each with its own
// colour so that which way the cube turns can be seen.
std::array<ColouredMesh, 6> makeCube() {
    constexpr float kHalf = 0.5F;
    const glm::vec3 x{kHalf, 0.0F, 0.0F};
    const glm::vec3 y{0.0F, kHalf, 0.0F};
    const glm::vec3 z{0.0F, 0.0F, kHalf};
    // Each face's across x up is its outward normal: y x z = +x, z x y = -x, and so on.
    return {
        cubeFace(x, y, z, {0.8F, 0.1F, 0.1F, 1.0F}),  // +X red
        cubeFace(-x, z, y, {0.1F, 0.8F, 0.8F, 1.0F}), // -X cyan
        cubeFace(y, z, x, {0.1F, 0.8F, 0.1F, 1.0F}),  // +Y green
        cubeFace(-y, x, z, {0.8F, 0.1F, 0.8F, 1.0F}), // -Y magenta
        cubeFace(z, x, y, {0.1F, 0.1F, 0.8F, 1.0F}),  // +Z blue
        cubeFace(-z, y, x, {0.8F, 0.8F, 0.1F, 1.0F}), // -Z yellow
    };
}

// Where one of the scene's cubes stands. It turns about its vertical axis, counterclockwise seen
// from above, by turnRate radians per second, starting from yaw.
struct CubePlacement {
    glm::vec3 position{0.0F, 0.0F, 0.0F};
    float yaw = 0.0F;
    float turnRate = 0.0F;
};

// Spread across about 20 metres, at different distances and heights. The second stands just
// behind the first as the camera sees it and is drawn after it, so it only looks right if the
// depth test hides the part of it the first one covers.
constexpr std::array kCubes{
    CubePlacement{.position = {0.0F, 0.5F, 0.0F}, .turnRate = std::numbers::pi_v<float> / 4.0F},
    CubePlacement{.position = {0.5F, 0.5F, -1.8F}, .yaw = 0.3F},
    CubePlacement{.position = {-4.0F, 0.5F, -3.0F}, .yaw = 0.6F},
    CubePlacement{.position = {5.0F, 1.5F, -6.0F}, .turnRate = -std::numbers::pi_v<float> / 2.0F},
    CubePlacement{.position = {-7.0F, 0.5F, -10.0F}, .yaw = 1.1F},
    CubePlacement{.position = {3.0F, 3.0F, -12.0F}, .yaw = 0.4F},
    CubePlacement{.position = {8.0F, 0.5F, 2.0F}},
    CubePlacement{.position = {-2.0F, 2.0F, -16.0F}, .yaw = 0.8F},
};

// Where the model stands: the centre of the bottom of its bounds rests here, beside the first cube
// and clear of every cube.
constexpr glm::vec3 kModelSpot{-2.0F, 0.0F, 1.5F};

// The ground: a level square kGroundSize metres along each side, centred under the origin, for
// shadows to fall on. It lies at the lowest point of the model and the cubes, so that what stands
// lowest stands on it and nothing sinks into it. Seen from above only: from below its triangles
// are back faces and are culled.
constexpr float kGroundSize = 50.0F;

constexpr float groundHeight() {
    constexpr float kCubeHalf = 0.5F;
    float lowest = kModelSpot.y;
    for (const CubePlacement& cube : kCubes) {
        // A cube turns only about its vertical axis, so its bottom stays level.
        lowest = std::min(lowest, cube.position.y - kCubeHalf);
    }
    return lowest;
}

ColouredMesh makeGround() {
    ColouredMesh ground;
    const float halfSize = kGroundSize / 2.0F;
    // across x up = +x x -z = +y, so it faces up.
    addSquare(ground, {0.0F, groundHeight(), 0.0F}, {halfSize, 0.0F, 0.0F},
              {0.0F, 0.0F, -halfSize});
    return ground;
}

// The ground and the cubes: their meshes, the ground's first, then the cube's six faces, and the
// drawables that draw them, the ground first, then each cube's faces, the cubes in the order of
// kCubes, then any added after them, such as a model's. Moving a scene keeps its drawables pointing
// at its meshes, which stay where their vector puts them. It must be destroyed before the renderer
// that made them.
struct Scene {
    std::vector<real::render::Mesh> meshes;
    std::vector<real::render::Drawable> drawables;
};

// Logs what failed and returns nothing if a mesh could not be created.
std::optional<Scene> createScene(real::render::Renderer& renderer) {
    const std::array ground{makeGround()};
    const std::array cube = makeCube();
    Scene scene;

    scene.meshes.reserve(ground.size() + cube.size());
    for (const std::span<const ColouredMesh> part :
         {std::span<const ColouredMesh>{ground}, std::span<const ColouredMesh>{cube}}) {
        for (const ColouredMesh& mesh : part) {
            auto created = renderer.createMesh(mesh.vertices, mesh.indices);
            if (!created) {
                REAL_LOG_CRITICAL(Application, "could not create a mesh: {}",
                                  real::render::toString(created.error()));
                return std::nullopt;
            }
            scene.meshes.push_back(std::move(*created));
        }
    }

    scene.drawables.reserve(ground.size() + (kCubes.size() * cube.size()));
    // The ground is a plain, mid-grey, rough dielectric, so that shadows on it are easy to see.
    scene.drawables.push_back(
        {.mesh = &scene.meshes.front(),
         .material = {.baseColor = {0.5F, 0.5F, 0.5F, 1.0F}, .metallic = 0.0F, .roughness = 0.9F}});
    for (std::size_t cubeIndex = 0; cubeIndex < kCubes.size(); ++cubeIndex) {
        for (std::size_t face = 0; face < cube.size(); ++face) {
            scene.drawables.push_back({.mesh = &scene.meshes.at(ground.size() + face),
                                       .material = {.baseColor = cube.at(face).baseColor}});
        }
    }
    return scene;
}

// How the cubes' surfaces reflect, whether they are seen from behind, and how much of them is
// drawn, which the Material panel edits. The default is a painted, single-sided, opaque dielectric
// with soft highlights.
struct CubeSurface {
    float metallic = 0.0F;
    float roughness = 0.5F;
    bool doubleSided = false;
    real::render::AlphaMode alphaMode = real::render::AlphaMode::Opaque;
    float alphaCutoff = 0.5F;
    // The base colour's alpha, the cubes' coverage, as they have no textures.
    float alpha = 1.0F;
};

// Gives every cube face the surface's metallic, roughness, sidedness, alpha mode, cutoff and
// alpha, keeping its own base colour's red, green and blue.
void surfaceCubes(Scene& scene, const CubeSurface& surface) {
    constexpr std::size_t kGroundDrawables = 1;
    constexpr std::size_t kFaces = 6;
    for (std::size_t index = 0; index < kCubes.size() * kFaces; ++index) {
        real::render::Material& material = scene.drawables.at(kGroundDrawables + index).material;
        material.metallic = surface.metallic;
        material.roughness = surface.roughness;
        material.doubleSided = surface.doubleSided;
        material.alphaMode = surface.alphaMode;
        material.alphaCutoff = surface.alphaCutoff;
        material.baseColor.w = surface.alpha;
    }
}

// Turns each cube's faces to where the cube stands the given number of seconds into the run.
void placeCubes(Scene& scene, float seconds) {
    constexpr std::size_t kGroundDrawables = 1;
    constexpr std::size_t kFaces = 6;
    for (std::size_t cubeIndex = 0; cubeIndex < kCubes.size(); ++cubeIndex) {
        const CubePlacement& placement = kCubes.at(cubeIndex);
        const glm::mat4 transform = glm::rotate(glm::translate(glm::mat4{1.0F}, placement.position),
                                                placement.yaw + (seconds * placement.turnRate),
                                                glm::vec3{0.0F, 1.0F, 0.0F});
        const std::size_t firstFace = kGroundDrawables + (cubeIndex * kFaces);
        for (std::size_t face = 0; face < kFaces; ++face) {
            scene.drawables.at(firstFace + face).transform = transform;
        }
    }
}

// The model loaded when none is given on the command line: this file in the assets folder that the
// build copies next to the executable.
constexpr std::string_view kDefaultModel = "Avocado.glb";

// A model's meshes and textures on the GPU. Like a scene's, they must be destroyed before the
// renderer that made them, and moving a GpuModel keeps drawables pointing at them.
struct GpuModel {
    // One for each of the model's meshes, in the same order. Empty for a mesh without triangles,
    // which the renderer cannot hold.
    std::vector<std::optional<real::render::Mesh>> meshes;
    // One for each of the model's images, in the same order.
    std::vector<real::render::Texture> textures;
};

// The two vertex types are copied field by field. A field added to one of them changes its size,
// which stops the build here until the copy below handles it
// (docs/adr/0023-fastgltf-and-the-asset-subsystem.md).
static_assert(sizeof(real::asset::Vertex) == sizeof(real::render::Vertex));

real::render::Vertex toRenderVertex(const real::asset::Vertex& vertex) {
    return {.position = vertex.position,
            .normal = vertex.normal,
            .uv = vertex.uv,
            .tangent = vertex.tangent};
}

// Creates the model's meshes and its images' textures on the GPU. Logs what failed and returns
// nothing if one could not be created.
std::optional<GpuModel> uploadModel(real::render::Renderer& renderer,
                                    const real::asset::Model& model) {
    GpuModel gpu;
    gpu.meshes.reserve(model.meshes.size());
    std::vector<real::render::Vertex> vertices;
    for (const real::asset::Mesh& mesh : model.meshes) {
        if (mesh.indices.empty()) {
            gpu.meshes.emplace_back();
            continue;
        }
        vertices.resize(mesh.vertices.size());
        std::ranges::transform(mesh.vertices, vertices.begin(), toRenderVertex);
        auto created = renderer.createMesh(vertices, mesh.indices);
        if (!created) {
            REAL_LOG_ERROR(Application, "could not create a mesh of the model: {}",
                           real::render::toString(created.error()));
            return std::nullopt;
        }
        gpu.meshes.emplace_back(std::move(*created));
    }

    gpu.textures.reserve(model.images.size());
    std::vector<std::span<const std::byte>> mips;
    for (const real::asset::Image& image : model.images) {
        mips.clear();
        for (const real::asset::MipLevel& level : image.mips) {
            mips.emplace_back(level.pixels);
        }
        const real::render::ColorEncoding encoding =
            image.encoding == real::asset::ColorEncoding::Srgb
                ? real::render::ColorEncoding::Srgb
                : real::render::ColorEncoding::Linear;
        auto created =
            renderer.createTexture({.size = image.size, .mips = mips, .encoding = encoding});
        if (!created) {
            REAL_LOG_ERROR(Application, "could not create a texture of the model: {}",
                           real::render::toString(created.error()));
            return std::nullopt;
        }
        gpu.textures.push_back(std::move(*created));
    }
    return gpu;
}

// The model's bounds in its own space: those of the vertices of every mesh a placement places.
// Nothing if no placement places a mesh with triangles, so that there is nothing to see.
std::optional<real::editor::Bounds> modelBounds(const real::asset::Model& model) {
    std::vector<real::editor::PlacedBox> boxes;
    boxes.reserve(model.placements.size());
    for (const real::asset::Placement& placement : model.placements) {
        const real::asset::Mesh& mesh = model.meshes.at(placement.mesh);
        if (mesh.indices.empty()) {
            continue;
        }
        constexpr float kInfinity = std::numeric_limits<float>::infinity();
        real::editor::Bounds box{.min = glm::vec3{kInfinity}, .max = glm::vec3{-kInfinity}};
        for (const real::asset::Vertex& vertex : mesh.vertices) {
            box.min = glm::min(box.min, vertex.position);
            box.max = glm::max(box.max, vertex.position);
        }
        boxes.push_back({.box = box, .transform = placement.transform});
    }
    if (boxes.empty()) {
        return std::nullopt;
    }
    return real::editor::boundsOf(boxes);
}

// The two subsystems name the same alpha modes, each with its own enum, as neither depends on the
// other.
real::render::AlphaMode alphaModeOf(real::asset::AlphaMode mode) {
    switch (mode) {
    case real::asset::AlphaMode::Opaque:
        return real::render::AlphaMode::Opaque;
    case real::asset::AlphaMode::Cutout:
        return real::render::AlphaMode::Cutout;
    case real::asset::AlphaMode::Transparent:
        return real::render::AlphaMode::Transparent;
    }
    REAL_UNREACHABLE();
}

// One drawable for each of the model's placements, drawing its mesh with its material where
// worldFromModel and the placement put it. The material's values mean the same in both, so they are
// used as given.
std::vector<real::render::Drawable> modelDrawables(const real::asset::Model& model,
                                                   const GpuModel& gpu,
                                                   const glm::mat4& worldFromModel) {
    std::vector<real::render::Drawable> drawables;
    drawables.reserve(model.placements.size());
    for (const real::asset::Placement& placement : model.placements) {
        const std::optional<real::render::Mesh>& mesh = gpu.meshes.at(placement.mesh);
        const real::asset::Material& material =
            model.materials.at(model.meshes.at(placement.mesh).material);
        const auto texture = [&gpu](const std::optional<std::size_t>& image) {
            return image ? &gpu.textures.at(*image) : nullptr;
        };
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
    return drawables;
}

// The model the sandbox shows, on the GPU, and its bounds where it stands in the world.
struct PlacedModel {
    GpuModel gpu;
    real::editor::Bounds bounds;
    // Where the model's drawables start in the scene's, and each one's normal texture, so that
    // normal mapping can be turned off and on again.
    std::size_t firstDrawable = 0;
    std::vector<const real::render::Texture*> normalTextures;
};

// Gives the model's drawables their normal textures, or takes them away, so that the model can be
// compared with and without them.
void mapNormals(std::vector<real::render::Drawable>& drawables, const PlacedModel& model,
                bool enabled) {
    for (std::size_t index = 0; index < model.normalTextures.size(); ++index) {
        drawables.at(model.firstDrawable + index).material.normalTexture =
            enabled ? model.normalTextures.at(index) : nullptr;
    }
}

// Loads the model at path, creates it on the GPU and stands it at kModelSpot, adding a drawable
// for each of its placements to the end of drawables. Logs why and returns nothing, leaving
// drawables as they were, if the model could not be loaded or created or has nothing to draw.
std::optional<PlacedModel> addModel(real::render::Renderer& renderer,
                                    const std::filesystem::path& path,
                                    std::vector<real::render::Drawable>& drawables) {
    const auto model = real::asset::loadModel(path);
    if (!model) {
        REAL_LOG_ERROR(Application, "could not load the model '{}': {}", path.string(),
                       real::asset::toString(model.error()));
        return std::nullopt;
    }
    const std::optional<real::editor::Bounds> bounds = modelBounds(*model);
    if (!bounds) {
        REAL_LOG_ERROR(Application, "the model '{}' has nothing to draw", path.string());
        return std::nullopt;
    }
    auto gpu = uploadModel(renderer, *model);
    if (!gpu) {
        return std::nullopt;
    }

    const glm::vec3 bottomCentre{(bounds->min.x + bounds->max.x) / 2.0F, bounds->min.y,
                                 (bounds->min.z + bounds->max.z) / 2.0F};
    const glm::vec3 offset = kModelSpot - bottomCentre;
    const std::vector<real::render::Drawable> added =
        modelDrawables(*model, *gpu, glm::translate(glm::mat4{1.0F}, offset));
    const std::size_t firstDrawable = drawables.size();
    drawables.insert(drawables.end(), added.begin(), added.end());
    std::vector<const real::render::Texture*> normalTextures(added.size());
    std::ranges::transform(
        added, normalTextures.begin(),
        [](const real::render::Drawable& drawable) { return drawable.material.normalTexture; });
    REAL_LOG_INFO(Application, "loaded the model '{}': {} meshes, {} placements, {} images",
                  path.string(), model->meshes.size(), model->placements.size(),
                  model->images.size());
    return PlacedModel{.gpu = std::move(*gpu),
                       .bounds = {.min = bounds->min + offset, .max = bounds->max + offset},
                       .firstDrawable = firstDrawable,
                       .normalTextures = std::move(normalTextures)};
}

// The fly camera's controls (README.md#running-the-sandbox). They steer only while flying;
// otherwise the keys, the mouse and the wheel are left to the tool UI or to the other drags. Keys
// are physical keys, so WASD stays in place on any keyboard layout.
real::editor::FlyCameraInput flyCameraInput(const real::platform::InputState& input,
                                            real::editor::CameraDrag drag) {
    using real::platform::Key;
    if (drag != real::editor::CameraDrag::Fly) {
        return {};
    }
    const auto axis = [&input](Key positive, Key negative) {
        return (input.isHeld(positive) ? 1.0F : 0.0F) - (input.isHeld(negative) ? 1.0F : 0.0F);
    };
    return {.move = {axis(Key::D, Key::A), axis(Key::E, Key::Q), axis(Key::W, Key::S)},
            .look = input.mouseDelta(),
            .speedSteps = input.wheelDelta(),
            .fast = input.isHeld(Key::LeftShift) || input.isHeld(Key::RightShift)};
}

// Decides whether a camera drag or the tool UI gets this frame's input
// (real/editor/input_ownership.hpp), updates drag to the camera drag that runs this frame, and
// returns what else the arbitration decided: whether the application's shortcuts apply and
// whether the wheel dollies. The right button flies, Alt with the left button orbits and the
// middle button pans. Every drag is mouse capture, so the mouse can turn the camera past the
// window's edges; since capture alone does not tell which drag runs, drag remembers it. If capture
// fails, or the window loses focus and the platform ends it, the drag ends and its button has to be
// pressed again. Call it after the tool UI's beginFrame(), which decides what the tool UI wants
// this frame.
real::editor::InputOwnership arbitrateInput(real::platform::Platform& platform,
                                            real::editor::CameraDrag& drag) {
    using real::editor::CameraDrag;
    using real::platform::Key;
    using real::platform::MouseButton;
    const real::platform::InputState& input = platform.input();
    ImGuiIO& io = ImGui::GetIO();
    const real::editor::InputOwnership ownership = real::editor::arbitrateInput(
        {.drag = input.isMouseCaptured() ? drag : CameraDrag::None,
         .flyButtonPressed = input.wasPressed(MouseButton::Right),
         .flyButtonHeld = input.isHeld(MouseButton::Right),
         .orbitButtonPressed = input.wasPressed(MouseButton::Left),
         .orbitButtonHeld = input.isHeld(MouseButton::Left),
         .orbitModifierHeld = input.isHeld(Key::LeftAlt) || input.isHeld(Key::RightAlt),
         .panButtonPressed = input.wasPressed(MouseButton::Middle),
         .panButtonHeld = input.isHeld(MouseButton::Middle),
         .toolUiWantsMouse = io.WantCaptureMouse,
         .toolUiWantsKeyboard = io.WantCaptureKeyboard});

    if (ownership.drag == CameraDrag::None) {
        platform.endMouseCapture();
    } else if (!input.isMouseCaptured()) {
        if (auto captured = platform.beginMouseCapture(); !captured) {
            REAL_LOG_WARN(Application, "could not capture the mouse: {}",
                          real::platform::toString(captured.error()));
        }
    }

    drag = input.isMouseCaptured() ? ownership.drag : CameraDrag::None;

    // During a drag, the tool UI neither hovers nor clicks what is under the hidden cursor, and a
    // text field that has the keyboard gets none of the keys that steer the camera. ImGui reads
    // these flags in its next NewFrame(), from the next frame on.
    constexpr ImGuiConfigFlags kNoInput = ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;
    if (input.isMouseCaptured()) {
        io.ConfigFlags |= kNoInput;
    } else {
        io.ConfigFlags &= ~kNoInput;
    }
    return ownership;
}

// Steers editorCamera with this frame's input: by the camera drag that runs, if any, and by the
// wheel when it dollies. windowHeight is the window size's height.
void steerCamera(real::editor::EditorCamera& editorCamera, const real::platform::InputState& input,
                 real::editor::CameraDrag drag, bool wheelDollies, int windowHeight,
                 std::chrono::nanoseconds frameTime) {
    using real::editor::CameraDrag;
    editorCamera.update(flyCameraInput(input, drag), frameTime);
    if (drag == CameraDrag::Orbit) {
        editorCamera.orbit(input.mouseDelta());
    }
    // A minimized window has no height, and nothing to pan in.
    if (drag == CameraDrag::Pan && windowHeight > 0) {
        editorCamera.pan(input.mouseDelta(), static_cast<float>(windowHeight));
    }
    if (wheelDollies) {
        editorCamera.dolly(input.wheelDelta());
    }
}

// A time in milliseconds, right-aligned to the same width as a missing one ("--"), so that the
// overlay's columns stay put while the numbers change.
std::string milliseconds(std::chrono::nanoseconds time) {
    return std::format("{:6.2f}", std::chrono::duration<double, std::milli>(time).count());
}

// One line of the stats overlay for one kind of time: its average and its longest.
std::string timeLine(std::string_view label, const std::optional<real::TimeSummary>& summary) {
    if (!summary) {
        return std::format("{} {:>6} ms  max {:>6}", label, "--", "--");
    }
    return std::format("{} {} ms  max {}", label, milliseconds(summary->average),
                       milliseconds(summary->longest));
}

// The stats overlay (see CONTEXT.md): fixed in the window's top-right corner, without a title,
// and letting every click through to the scene. Shows "--" for what has not been measured yet.
// With vsync off it says so, since the numbers are then no longer limited by the display.
// Call it between the tool UI's beginFrame() and endFrame().
void showStatsOverlay(const std::optional<real::FrameSummary>& summary, bool vsync) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    // Half a line from the corner, so that the margin grows with the display scale like the text.
    const float margin = ImGui::GetFontSize() / 2.0F;
    ImGui::SetNextWindowPos(
        {viewport.WorkPos.x + viewport.WorkSize.x - margin, viewport.WorkPos.y + margin},
        ImGuiCond_Always, {1.0F, 0.0F});
    constexpr float kBackgroundAlpha = 0.35F;
    ImGui::SetNextWindowBgAlpha(kBackgroundAlpha);
    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##stats overlay", nullptr, kFlags)) {
        const std::string frameLine =
            summary ? std::format("{:4.0f} FPS {} ms", summary->framesPerSecond,
                                  milliseconds(summary->frameTime.average))
                    : std::format("{:>4} FPS {:>6} ms", "--", "--");
        ImGui::TextUnformatted(frameLine.c_str());
        const std::string cpuLine =
            timeLine("CPU", summary ? std::optional{summary->cpuTime} : std::nullopt);
        ImGui::TextUnformatted(cpuLine.c_str());
        const std::string gpuLine = timeLine("GPU", summary ? summary->gpuTime : std::nullopt);
        ImGui::TextUnformatted(gpuLine.c_str());
        if (!vsync) {
            ImGui::TextUnformatted("vsync off");
        }
    }
    ImGui::End();
}

// Each panel is pinned to a corner of the window, placed again every frame so that it follows the
// window's edges when the window is resized, and sized to its contents.
constexpr ImGuiWindowFlags kPinnedPanelFlags =
    ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking;

// The tone mappers the Rendering panel offers, in the order it lists them, with their names.
struct ToneMapperChoice {
    real::render::ToneMapper toneMapper;
    const char* name;
};
constexpr std::array kToneMapperChoices{
    ToneMapperChoice{.toneMapper = real::render::ToneMapper::PbrNeutral, .name = "PBR Neutral"},
    ToneMapperChoice{.toneMapper = real::render::ToneMapper::AgX, .name = "AgX"},
    ToneMapperChoice{.toneMapper = real::render::ToneMapper::None, .name = "None (clip)"},
};

// The Rendering panel's shadow settings (docs/adr/0028-directional-light-shadows.md). Turning
// shadows or the cascade tint off and on is logged; the rest apply without being logged, as they
// change on every frame they are dragged. A split blend of 0 spaces the cascades evenly, 1
// logarithmically.
void showShadowControls(real::render::Shadows& shadows) {
    if (ImGui::Checkbox("Shadows", &shadows.enabled)) {
        REAL_LOG_INFO(Application, "shadows {}", shadows.enabled ? "on" : "off");
    }
    // From a table top to a wide landscape; well beyond any near plane the camera panel allows. The
    // further shadows reach, the coarser they get.
    constexpr float kMinShadowDistance = 1.0F;   // metres
    constexpr float kMaxShadowDistance = 500.0F; // metres
    float distance = shadows.distance;
    if (ImGui::SliderFloat("Distance", &distance, kMinShadowDistance, kMaxShadowDistance, "%.1f m",
                           ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic) &&
        std::isfinite(distance)) {
        shadows.distance = distance;
    }
    float splitBlend = shadows.splitBlend;
    if (ImGui::SliderFloat("Split blend", &splitBlend, 0.0F, 1.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp) &&
        std::isfinite(splitBlend)) {
        shadows.splitBlend = splitBlend;
    }
    if (ImGui::Checkbox("Tint cascades", &shadows.tintCascades)) {
        REAL_LOG_INFO(Application, "cascade tint {}", shadows.tintCascades ? "on" : "off");
    }
    // Ranges wide enough to show both shadow acne and shadows detached from what casts them. A
    // change to either bias makes the renderer recreate the shadow pass's pipeline on that frame.
    constexpr int kMaxConstantDepthBias = 1000000;
    constexpr float kMaxSlopeScaledDepthBias = 10.0F;
    constexpr float kMaxNormalOffset = 5.0F; // texels
    constexpr float kMaxFilterRadius = 5.0F; // texels
    ImGui::SliderInt("Constant bias", &shadows.constantDepthBias, 0, kMaxConstantDepthBias, "%d",
                     ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
    float slopeBias = shadows.slopeScaledDepthBias;
    if (ImGui::SliderFloat("Slope bias", &slopeBias, 0.0F, kMaxSlopeScaledDepthBias, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp) &&
        std::isfinite(slopeBias)) {
        shadows.slopeScaledDepthBias = slopeBias;
    }
    float normalOffset = shadows.normalOffset;
    if (ImGui::SliderFloat("Normal offset", &normalOffset, 0.0F, kMaxNormalOffset, "%.2f texels",
                           ImGuiSliderFlags_AlwaysClamp) &&
        std::isfinite(normalOffset)) {
        shadows.normalOffset = normalOffset;
    }
    float filterRadius = shadows.filterRadius;
    if (ImGui::SliderFloat("Filter radius", &filterRadius, 0.0F, kMaxFilterRadius, "%.2f texels",
                           ImGuiSliderFlags_AlwaysClamp) &&
        std::isfinite(filterRadius)) {
        shadows.filterRadius = filterRadius;
    }
}

// The Rendering panel: how frames are presented and how the exposed scene is tone mapped. Turning
// vsync on or off applies from this frame on and is logged (docs/adr/0020-turning-vsync-off.md),
// as does picking another tone mapper
// (docs/adr/0026-physically-based-shading-in-physical-light-units.md), turning the model's normal
// maps off and on, to compare (docs/adr/0027-mikktspace-for-tangents.md); showShadowControls()
// says how its shadow settings apply. Call it between the tool UI's beginFrame() and endFrame().
void showRenderingPanel(bool& vsync, real::render::ToneMapper& toneMapper, bool& normalMapping,
                        real::render::Shadows& shadows) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    const float margin = ImGui::GetFontSize() / 2.0F;
    // In the bottom-left corner, out of the way of the camera panel above it.
    ImGui::SetNextWindowPos(
        {viewport.WorkPos.x + margin, viewport.WorkPos.y + viewport.WorkSize.y - margin},
        ImGuiCond_Always, {0.0F, 1.0F});
    if (!ImGui::Begin("Rendering", nullptr, kPinnedPanelFlags)) {
        ImGui::End();
        return;
    }
    if (ImGui::Checkbox("Vsync", &vsync)) {
        REAL_LOG_INFO(Application, "vsync {}", vsync ? "on" : "off");
    }
    const auto current =
        std::ranges::find(kToneMapperChoices, toneMapper, &ToneMapperChoice::toneMapper);
    if (ImGui::BeginCombo("Tone mapper",
                          current != kToneMapperChoices.end() ? current->name : "")) {
        for (const ToneMapperChoice& choice : kToneMapperChoices) {
            const bool selected = choice.toneMapper == toneMapper;
            if (ImGui::Selectable(choice.name, selected) && !selected) {
                toneMapper = choice.toneMapper;
                REAL_LOG_INFO(Application, "tone mapper {}", choice.name);
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::Checkbox("Normal maps", &normalMapping)) {
        REAL_LOG_INFO(Application, "normal maps {}", normalMapping ? "on" : "off");
    }

    ImGui::SeparatorText("Shadows");
    showShadowControls(shadows);
    ImGui::End();
}

// A light's colour as the Lighting panel edits it: a tint whose brightest channel is 1 and a
// strength, so that the strength can have a logarithmic slider of its own. Linear, not
// sRGB-encoded.
struct TintedStrength {
    glm::vec3 tint{1.0F, 1.0F, 1.0F};
    float strength = 0.0F;
};

TintedStrength splitStrength(glm::vec3 color) {
    const float strength = std::max({color.x, color.y, color.z});
    return {.tint = strength > 0.0F ? color / strength : glm::vec3{1.0F, 1.0F, 1.0F},
            .strength = strength};
}

// What the Lighting panel edits: the frame's directional light as where it is in the sky, a colour
// and an illuminance in lux, and the ambient light's sky and ground, each a colour and a luminance
// in nits. Colours are linear, not sRGB-encoded, each channel from 0 to 1.
struct Lighting {
    // In radians, as real::editor::lightDirection() takes them: elevation from 0 at the horizon to
    // pi/2 straight overhead, azimuth from 0 towards -Z, turning clockwise seen from above.
    float elevation = 0.0F;
    float azimuth = 0.0F;
    glm::vec3 color{1.0F, 1.0F, 1.0F};
    float illuminance = 0.0F;
    TintedStrength sky;
    TintedStrength ground;
};

real::render::DirectionalLight directionalLight(const Lighting& lighting) {
    return {.direction = real::editor::lightDirection(lighting.elevation, lighting.azimuth),
            .color = lighting.color,
            .illuminance = lighting.illuminance};
}

real::render::AmbientLight ambientLight(const Lighting& lighting) {
    return {.sky = lighting.sky.tint * lighting.sky.strength,
            .ground = lighting.ground.tint * lighting.ground.strength};
}

// A time of day the Lighting panel offers: a directional light where it stands in the sky, in
// degrees as the panel shows them, and an ambient light, in real-world units, and the exposure, in
// EV100, that a photographer would pick for them. Real light from noon to sunset spans more than
// the tone mapper can hold at one exposure, so a preset sets the camera's too.
struct LightingPreset {
    const char* name = "";
    float elevationDegrees = 0.0F;
    float azimuthDegrees = 0.0F;
    glm::vec3 color{1.0F, 1.0F, 1.0F};
    float illuminance = 0.0F;
    real::render::AmbientLight ambient;
    float ev100 = 0.0F;
};

// Noon is the sandbox's default: the renderer's default light's colour and strength, its ambient
// light and the camera's default exposure, with the light 45 degrees up, to the right of and
// behind the starting camera, so that from there shadows fall to the left of what casts them
// rather than hidden behind it. Overcast and sunset are typical values for their skies, with
// exposures that show a mid-grey surface about as bright as noon does.
const std::array kLightingPresets{
    LightingPreset{.name = "Noon",
                   .elevationDegrees = 45.0F,
                   .azimuthDegrees = 120.0F,
                   .color = real::render::DirectionalLight{}.color,
                   .illuminance = real::render::DirectionalLight{}.illuminance,
                   .ambient = real::render::AmbientLight{},
                   .ev100 = real::render::Camera{}.ev100},
    // The sun is hidden, high behind the camera; what is left of it through the clouds still gives
    // the scene a side that is a little brighter. The light comes mostly from a grey sky.
    LightingPreset{
        .name = "Overcast",
        .elevationDegrees = 63.0F,
        .azimuthDegrees = 180.0F,
        .color = {1.0F, 1.0F, 1.0F},
        .illuminance = 2'000.0F,
        .ambient = {.sky = {3'900.0F, 4'000.0F, 4'200.0F}, .ground = {800.0F, 800.0F, 750.0F}},
        .ev100 = 12.0F},
    // A low, orange sun about 5 degrees above the horizon, from behind the camera's left, under
    // a dim sky that is still blue overhead.
    LightingPreset{.name = "Sunset",
                   .elevationDegrees = 5.0F,
                   .azimuthDegrees = 225.0F,
                   .color = {1.0F, 0.5F, 0.25F},
                   .illuminance = 8'000.0F,
                   .ambient = {.sky = {300.0F, 300.0F, 450.0F}, .ground = {80.0F, 60.0F, 40.0F}},
                   .ev100 = 11.0F},
};

Lighting lightingOf(const LightingPreset& preset) {
    return {.elevation = glm::radians(preset.elevationDegrees),
            .azimuth = glm::radians(preset.azimuthDegrees),
            .color = preset.color,
            .illuminance = preset.illuminance,
            .sky = splitStrength(preset.ambient.sky),
            .ground = splitStrength(preset.ambient.ground)};
}

Lighting defaultLighting() {
    return lightingOf(kLightingPresets.front());
}

// A panorama the Lighting panel offers as the environment, from the assets folder next to the
// executable (assets/README.md).
struct EnvironmentChoice {
    const char* name = "";
    std::string_view file;
};

constexpr std::array kEnvironmentChoices{
    EnvironmentChoice{.name = "Sunny", .file = "qwantani_noon_puresky_2k.hdr"},
    EnvironmentChoice{.name = "Studio", .file = "studio_small_09_2k.hdr"},
};

// How bright an environment is made, as EnvironmentDesc takes it: the illuminance in lux it gives
// a surface facing up, and the luminance ceiling its panorama's sun is clamped to.
struct EnvironmentBrightness {
    float illuminance = real::render::EnvironmentDesc{}.illuminance;
    float luminanceCeiling = real::render::EnvironmentDesc{}.luminanceCeiling;

    bool operator==(const EnvironmentBrightness&) const = default;
};

// An environment, the panorama it was made from and how bright it was made, so that it can be made
// again at another brightness without reading the file again. A 2K panorama keeps 24 MiB of floats.
struct LoadedEnvironment {
    real::asset::HdrImage panorama;
    real::render::Environment environment;
    EnvironmentBrightness brightness;
};

// One environment per choice, made at start-up at the default brightness; empty where the panorama
// could not be loaded or the environment made.
using Environments = std::array<std::optional<LoadedEnvironment>, kEnvironmentChoices.size()>;

// Makes an environment of the panorama as bright as asked, logging why it could not be made.
std::optional<real::render::Environment> makeEnvironment(real::render::Renderer& renderer,
                                                         const real::asset::HdrImage& panorama,
                                                         EnvironmentBrightness brightness,
                                                         std::string_view name) {
    auto environment =
        renderer.createEnvironment({.size = panorama.size,
                                    .pixels = panorama.pixels,
                                    .illuminance = brightness.illuminance,
                                    .luminanceCeiling = brightness.luminanceCeiling});
    if (!environment) {
        REAL_LOG_ERROR(Application, "could not make an environment of '{}': {}", name,
                       real::render::toString(environment.error()));
        return std::nullopt;
    }
    return std::move(*environment);
}

// Makes the environments at the default brightness, logging why any could not be made. The
// renderer must outlive them.
Environments createEnvironments(real::render::Renderer& renderer) {
    Environments environments;
    const auto directory = real::platform::executableDirectory();
    if (!directory) {
        REAL_LOG_ERROR(Application, "could not find the panoramas: {}",
                       real::platform::toString(directory.error()));
        return environments;
    }
    for (auto&& [made, choice] : std::views::zip(environments, kEnvironmentChoices)) {
        const std::filesystem::path path = *directory / "assets" / choice.file;
        auto panorama = real::asset::loadHdrImage(path);
        if (!panorama) {
            REAL_LOG_ERROR(Application, "could not load the panorama '{}': {}", path.string(),
                           real::asset::toString(panorama.error()));
            continue;
        }
        const EnvironmentBrightness brightness;
        auto environment = makeEnvironment(renderer, *panorama, brightness, path.string());
        if (!environment) {
            continue;
        }
        made.emplace(LoadedEnvironment{.panorama = std::move(*panorama),
                                       .environment = std::move(*environment),
                                       .brightness = brightness});
    }
    return environments;
}

// What the Lighting panel edits about the environment, as FrameDesc takes it.
struct EnvironmentSettings {
    // An index into kEnvironmentChoices; none shows no environment.
    std::optional<std::size_t> choice;
    // In radians; positive turns the environment counterclockwise seen from above.
    float yaw = 0.0F;
    bool shown = true;
    // How bright the chosen environment is to be made.
    EnvironmentBrightness brightness;
    // What the brightness sliders show. It becomes the brightness once a slider is let go, rather
    // than on every step of a drag, since making an environment takes a while.
    EnvironmentBrightness editedBrightness;
};

// The first environment that could be made, shown as the background.
EnvironmentSettings defaultEnvironmentSettings(const Environments& environments) {
    const auto made = std::ranges::find_if(
        environments, [](const auto& environment) { return environment.has_value(); });
    EnvironmentSettings settings;
    if (made != environments.end()) {
        settings.choice = static_cast<std::size_t>(made - environments.begin());
    }
    return settings;
}

// The environment the settings pick, if it could be made.
const real::render::Environment* chosenEnvironment(const Environments& environments,
                                                   const EnvironmentSettings& settings) {
    if (!settings.choice) {
        return nullptr;
    }
    const std::optional<LoadedEnvironment>& loaded = environments.at(*settings.choice);
    return loaded ? &loaded->environment : nullptr;
}

// Makes the chosen environment again if it was made at another brightness than the settings ask
// for. The old one is destroyed right away; the renderer frees its GPU memory once no frame in
// flight still uses it. If the new one cannot be made, the old one stays, and the settings go back
// to its brightness.
void matchBrightness(real::render::Renderer& renderer, Environments& environments,
                     EnvironmentSettings& settings) {
    if (!settings.choice) {
        return;
    }
    std::optional<LoadedEnvironment>& chosen = environments.at(*settings.choice);
    if (!chosen || chosen->brightness == settings.brightness) {
        return;
    }
    LoadedEnvironment& loaded = *chosen;
    const char* const name = kEnvironmentChoices.at(*settings.choice).name;
    auto remade = makeEnvironment(renderer, loaded.panorama, settings.brightness, name);
    if (!remade) {
        settings.brightness = loaded.brightness;
        settings.editedBrightness = loaded.brightness;
        return;
    }
    loaded.environment = std::move(*remade);
    loaded.brightness = settings.brightness;
    REAL_LOG_INFO(Application, "environment {} made again at {:.0f} lux, clamped at {}", name,
                  settings.brightness.illuminance, settings.brightness.luminanceCeiling);
}

// The Lighting panel's environment controls: which environment, if any, its yaw in degrees,
// whether it is shown behind the scene, and how bright it is made. A choice whose environment
// could not be made is greyed out.
void showEnvironmentControls(EnvironmentSettings& settings, const Environments& environments) {
    const char* const current =
        settings.choice ? kEnvironmentChoices.at(*settings.choice).name : "None";
    if (ImGui::BeginCombo("Environment", current)) {
        if (ImGui::Selectable("None", !settings.choice) && settings.choice) {
            settings.choice.reset();
            REAL_LOG_INFO(Application, "no environment");
        }
        for (std::size_t index = 0; index < kEnvironmentChoices.size(); ++index) {
            const bool selected = settings.choice == index;
            ImGui::BeginDisabled(!environments.at(index).has_value());
            if (ImGui::Selectable(kEnvironmentChoices.at(index).name, selected) && !selected) {
                settings.choice = index;
                REAL_LOG_INFO(Application, "environment {}", kEnvironmentChoices.at(index).name);
            }
            ImGui::EndDisabled();
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    float yaw = settings.yaw;
    if (ImGui::SliderAngle("Yaw", &yaw, -180.0F, 180.0F, "%.1f deg",
                           ImGuiSliderFlags_AlwaysClamp) &&
        std::isfinite(yaw)) {
        settings.yaw = yaw;
    }
    if (ImGui::BeginItemTooltip()) {
        ImGui::TextUnformatted("Turns the environment about +Y, counterclockwise seen from\n"
                               "above: at 90 deg what was towards +X is towards -Z");
        ImGui::EndTooltip();
    }
    ImGui::Checkbox("Show as background", &settings.shown);

    // Logarithmic, as the panel's other light strengths are. Neither may reach 0.
    constexpr ImGuiSliderFlags kLogarithmic =
        ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp;
    const auto applyWhenLetGo = [](float edited, float& applied) {
        if (ImGui::IsItemDeactivatedAfterEdit() && std::isfinite(edited)) {
            applied = edited;
        }
    };
    ImGui::SliderFloat("Env. illuminance", &settings.editedBrightness.illuminance, 100.0F,
                       150'000.0F, "%.0f lux", kLogarithmic);
    applyWhenLetGo(settings.editedBrightness.illuminance, settings.brightness.illuminance);
    if (ImGui::BeginItemTooltip()) {
        ImGui::TextUnformatted("What the environment gives a surface facing up, once its sun is\n"
                               "clamped away. A clear sky gives about 16 000 lux.");
        ImGui::EndTooltip();
    }
    ImGui::SliderFloat("Clamp ceiling", &settings.editedBrightness.luminanceCeiling, 0.1F,
                       1'000'000.0F, "%.2f", kLogarithmic);
    applyWhenLetGo(settings.editedBrightness.luminanceCeiling,
                   settings.brightness.luminanceCeiling);
    if (ImGui::BeginItemTooltip()) {
        ImGui::TextUnformatted(
            "The luminance, in the panorama's own units, above which its pixels\n"
            "are dimmed, to keep its sun from lighting the scene a second time");
        ImGui::EndTooltip();
    }
}

// The Lighting panel: the light's elevation and azimuth in degrees, its colour and illuminance in
// lux, and the ambient light's sky and ground, each a colour and a luminance in nits, applied from
// this frame on, so that normals and shadows can be checked by moving the light
// (docs/adr/0026-physically-based-shading-in-physical-light-units.md,
// docs/adr/0028-directional-light-shadows.md). Each preset button sets all of them and
// editorCamera's exposure. Below them, the environment's controls
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md), which the presets leave alone.
// While an environment is chosen it lights the scene instead of the ambient light, whose controls
// are then greyed out. Call it between the tool UI's beginFrame() and endFrame().
void showLightingPanel(Lighting& lighting, real::editor::EditorCamera& editorCamera,
                       EnvironmentSettings& environment, const Environments& environments) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    const float margin = ImGui::GetFontSize() / 2.0F;
    // In the bottom-right corner, out of the way of the other panels and the stats overlay.
    ImGui::SetNextWindowPos({viewport.WorkPos.x + viewport.WorkSize.x - margin,
                             viewport.WorkPos.y + viewport.WorkSize.y - margin},
                            ImGuiCond_Always, {1.0F, 1.0F});
    if (!ImGui::Begin("Lighting", nullptr, kPinnedPanelFlags)) {
        ImGui::End();
        return;
    }

    // As in the camera panel, an edit typed as "inf" or "nan" is dropped.
    const auto finite = [](auto... values) { return (std::isfinite(values) && ...); };
    constexpr ImGuiSliderFlags kClamp = ImGuiSliderFlags_AlwaysClamp;
    // The values are linear, so ImGui's colour swatches show them darker than they are drawn.
    constexpr ImGuiColorEditFlags kLinear = ImGuiColorEditFlags_Float;
    // Shown while the mouse rests on the control drawn last.
    const auto explain = [](const char* text) {
        if (ImGui::BeginItemTooltip()) {
            ImGui::TextUnformatted(text);
            ImGui::EndTooltip();
        }
    };

    float elevation = lighting.elevation;
    if (ImGui::SliderAngle("Elevation", &elevation, 0.0F, 90.0F, "%.1f deg", kClamp) &&
        finite(elevation)) {
        lighting.elevation = elevation;
    }
    explain("0 deg on the horizon, 90 deg straight overhead");
    float azimuth = lighting.azimuth;
    if (ImGui::SliderAngle("Azimuth", &azimuth, 0.0F, 360.0F, "%.1f deg", kClamp) &&
        finite(azimuth)) {
        lighting.azimuth = azimuth;
    }
    explain("0 deg towards -Z, where the camera looks with no yaw; turns clockwise\n"
            "seen from above, so 90 deg is towards +X");
    glm::vec3 color = lighting.color;
    if (ImGui::ColorEdit3("Colour", &color.x, kLinear) && finite(color.x, color.y, color.z)) {
        lighting.color = color;
    }
    // Logarithmic, since light in the real world spans many orders of magnitude: from a dim room
    // to a clear sun, from a night sky to a bright day's.
    constexpr ImGuiSliderFlags kLogarithmic = ImGuiSliderFlags_Logarithmic | kClamp;
    constexpr float kMaxIlluminance = 150'000.0F; // lux, a little above the brightest sun
    float illuminance = lighting.illuminance;
    if (ImGui::SliderFloat("Illuminance", &illuminance, 0.0F, kMaxIlluminance, "%.0f lux",
                           kLogarithmic) &&
        finite(illuminance)) {
        lighting.illuminance = illuminance;
    }
    constexpr float kMaxLuminance = 20'000.0F; // nits, a little above a bright sky
    const auto editTintedStrength = [&](const char* colorLabel, const char* strengthLabel,
                                        TintedStrength& light) {
        glm::vec3 tint = light.tint;
        if (ImGui::ColorEdit3(colorLabel, &tint.x, kLinear) && finite(tint.x, tint.y, tint.z)) {
            light.tint = tint;
        }
        float strength = light.strength;
        if (ImGui::SliderFloat(strengthLabel, &strength, 0.0F, kMaxLuminance, "%.0f nits",
                               kLogarithmic) &&
            finite(strength)) {
            light.strength = strength;
        }
    };
    const bool environmentLights = chosenEnvironment(environments, environment) != nullptr;
    ImGui::BeginDisabled(environmentLights);
    editTintedStrength("Sky colour", "Sky luminance", lighting.sky);
    editTintedStrength("Ground colour", "Ground luminance", lighting.ground);
    if (environmentLights) {
        ImGui::TextUnformatted("The environment lights the scene instead");
    }
    ImGui::EndDisabled();

    for (const LightingPreset& preset : kLightingPresets) {
        if (&preset != kLightingPresets.data()) {
            ImGui::SameLine();
        }
        if (ImGui::Button(preset.name)) {
            lighting = lightingOf(preset);
            editorCamera.setExposure(preset.ev100);
        }
    }
    ImGui::SeparatorText("Environment");
    showEnvironmentControls(environment, environments);
    ImGui::End();
}

// The alpha modes the Material panel offers, in the order it lists them, with their names.
struct AlphaModeChoice {
    real::render::AlphaMode alphaMode;
    const char* name;
};
constexpr std::array kAlphaModeChoices{
    AlphaModeChoice{.alphaMode = real::render::AlphaMode::Opaque, .name = "Opaque"},
    AlphaModeChoice{.alphaMode = real::render::AlphaMode::Cutout, .name = "Cut-out"},
    AlphaModeChoice{.alphaMode = real::render::AlphaMode::Transparent, .name = "Transparent"},
};

// The Material panel: the cubes' metallic and roughness, from 0 to 1, applied from this frame on,
// to see how the BRDF looks across its range
// (docs/adr/0026-physically-based-shading-in-physical-light-units.md); whether they are
// double-sided, seen from inside a cube once the camera moves into it; and their alpha mode, alpha
// cutoff and base colour alpha, which cut whole cubes out once the alpha falls below the cutoff, or
// let what is behind transparent cubes show through them
// (docs/adr/0030-cut-out-and-transparent-materials.md). Call it between the tool UI's beginFrame()
// and endFrame().
void showMaterialPanel(CubeSurface& surface) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    const float margin = ImGui::GetFontSize() / 2.0F;
    // Halfway down the right edge, between the stats overlay and the lighting panel.
    ImGui::SetNextWindowPos({viewport.WorkPos.x + viewport.WorkSize.x - margin,
                             viewport.WorkPos.y + (viewport.WorkSize.y / 2.0F)},
                            ImGuiCond_Always, {1.0F, 0.5F});
    if (!ImGui::Begin("Cube material", nullptr, kPinnedPanelFlags)) {
        ImGui::End();
        return;
    }
    // As in the other panels, an edit typed as "inf" or "nan" is dropped.
    constexpr ImGuiSliderFlags kClamp = ImGuiSliderFlags_AlwaysClamp;
    float metallic = surface.metallic;
    if (ImGui::SliderFloat("Metallic", &metallic, 0.0F, 1.0F, "%.2f", kClamp) &&
        std::isfinite(metallic)) {
        surface.metallic = metallic;
    }
    float roughness = surface.roughness;
    if (ImGui::SliderFloat("Roughness", &roughness, 0.0F, 1.0F, "%.2f", kClamp) &&
        std::isfinite(roughness)) {
        surface.roughness = roughness;
    }
    ImGui::Checkbox("Double-sided", &surface.doubleSided);
    const auto current =
        std::ranges::find(kAlphaModeChoices, surface.alphaMode, &AlphaModeChoice::alphaMode);
    if (ImGui::BeginCombo("Alpha mode", current != kAlphaModeChoices.end() ? current->name : "")) {
        for (const AlphaModeChoice& choice : kAlphaModeChoices) {
            const bool selected = choice.alphaMode == surface.alphaMode;
            if (ImGui::Selectable(choice.name, selected)) {
                surface.alphaMode = choice.alphaMode;
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    float alphaCutoff = surface.alphaCutoff;
    if (ImGui::SliderFloat("Alpha cutoff", &alphaCutoff, 0.0F, 1.0F, "%.2f", kClamp) &&
        std::isfinite(alphaCutoff)) {
        surface.alphaCutoff = alphaCutoff;
    }
    float alpha = surface.alpha;
    if (ImGui::SliderFloat("Base colour alpha", &alpha, 0.0F, 1.0F, "%.2f", kClamp) &&
        std::isfinite(alpha)) {
        surface.alpha = alpha;
    }
    ImGui::End();
}

// The ranges the camera panel offers, chosen only to keep its controls usable. EditorCamera itself
// accepts any field of view between 0 and pi and any sensitivity greater than 0.
constexpr float kMinFieldOfViewDegrees = 20.0F;
constexpr float kMaxFieldOfViewDegrees = 120.0F;
constexpr float kMinSensitivity = 0.0005F; // radians per window size unit
constexpr float kMaxSensitivity = 0.01F;   // radians per window size unit
constexpr float kMinEv100 = -2.0F;
constexpr float kMaxEv100 = 18.0F;

// The camera panel (see CONTEXT.md): where the camera is, which way it looks and how wide, its
// exposure, and how the camera is steered, the pivot distance included. It shows editorCamera's
// values as they are this frame, and an edit applies to editorCamera at once, so this frame is
// already rendered with it. Angles are shown in degrees and kept in radians
// (docs/math-conventions.md). Reset goes back to startingView and startingPivotDistance, keeping
// the exposure, speed and sensitivity, which are settings rather than part of the view. Call it
// between the tool UI's beginFrame() and endFrame().
void showCameraPanel(real::editor::EditorCamera& editorCamera,
                     const real::render::Camera& startingView, float startingPivotDistance) {
    using real::editor::EditorCamera;
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    const float margin = ImGui::GetFontSize() / 2.0F;
    ImGui::SetNextWindowPos({viewport.WorkPos.x + margin, viewport.WorkPos.y + margin},
                            ImGuiCond_Always);
    if (!ImGui::Begin("Camera", nullptr, kPinnedPanelFlags)) {
        ImGui::End();
        return;
    }

    // Typing into a field accepts "inf" and "nan", which EditorCamera does not; such an edit is
    // dropped rather than applied.
    const auto finite = [](auto... values) { return (std::isfinite(values) && ...); };
    constexpr ImGuiSliderFlags kClamp = ImGuiSliderFlags_AlwaysClamp;

    glm::vec3 position = editorCamera.camera().position;
    constexpr float kMetresPerPixel = 0.05F;
    if (ImGui::DragFloat3("Position", &position.x, kMetresPerPixel, 0.0F, 0.0F, "%.2f m") &&
        finite(position.x, position.y, position.z)) {
        editorCamera.setPosition(position);
    }

    float yaw = editorCamera.yaw();
    if (ImGui::SliderAngle("Yaw", &yaw, -180.0F, 180.0F, "%.1f deg", kClamp) && finite(yaw)) {
        editorCamera.setYaw(yaw);
    }
    float pitch = editorCamera.pitch();
    const float maxPitchDegrees = glm::degrees(EditorCamera::kMaxPitch);
    if (ImGui::SliderAngle("Pitch", &pitch, -maxPitchDegrees, maxPitchDegrees, "%.1f deg",
                           kClamp) &&
        finite(pitch)) {
        editorCamera.setPitch(pitch);
    }
    float fieldOfView = editorCamera.camera().verticalFieldOfView;
    if (ImGui::SliderAngle("Vertical FOV", &fieldOfView, kMinFieldOfViewDegrees,
                           kMaxFieldOfViewDegrees, "%.1f deg", kClamp) &&
        finite(fieldOfView)) {
        editorCamera.setVerticalFieldOfView(fieldOfView);
    }

    // A clear sun wants about 15, an overcast day about 12, a lit room about 7. A step up halves
    // the light the camera lets through.
    float ev100 = editorCamera.camera().ev100;
    if (ImGui::SliderFloat("Exposure", &ev100, kMinEv100, kMaxEv100, "%.1f EV100", kClamp) &&
        finite(ev100)) {
        editorCamera.setExposure(ev100);
    }

    // Logarithmic, like the wheel's steps, so that slow speeds get as much of the slider as fast
    // ones.
    constexpr ImGuiSliderFlags kLogarithmic = ImGuiSliderFlags_Logarithmic | kClamp;
    float speed = editorCamera.speed();
    if (ImGui::SliderFloat("Fly speed", &speed, EditorCamera::kMinSpeed, EditorCamera::kMaxSpeed,
                           "%.2f m/s", kLogarithmic) &&
        finite(speed)) {
        editorCamera.setSpeed(speed);
    }
    float sensitivity = editorCamera.sensitivity();
    if (ImGui::SliderFloat("Mouse sensitivity", &sensitivity, kMinSensitivity, kMaxSensitivity,
                           "%.4f rad/unit", kLogarithmic) &&
        finite(sensitivity)) {
        editorCamera.setSensitivity(sensitivity);
    }
    // Moves the pivot along where the camera looks; the camera stays where it is.
    float pivotDistance = editorCamera.pivotDistance();
    if (ImGui::SliderFloat("Pivot distance", &pivotDistance, EditorCamera::kMinPivotDistance,
                           EditorCamera::kMaxPivotDistance, "%.2f m", kLogarithmic) &&
        finite(pivotDistance)) {
        editorCamera.setPivotDistance(pivotDistance);
    }

    if (ImGui::Button("Reset camera")) {
        const float keptExposure = editorCamera.camera().ev100;
        const float keptSpeed = editorCamera.speed();
        const float keptSensitivity = editorCamera.sensitivity();
        editorCamera = EditorCamera{startingView, startingPivotDistance};
        editorCamera.setExposure(keptExposure);
        editorCamera.setSpeed(keptSpeed);
        editorCamera.setSensitivity(keptSensitivity);
    }
    ImGui::End();
}

struct Options {
    // Stop after this many frames, as if the user had quit. Lets the smoke test run the whole
    // lifecycle without anyone closing the window.
    std::optional<std::uint64_t> maxFrames;
    // Has the GPU validate shader resource accesses too; much slower. Needs a build with
    // assertions enabled.
    bool gpuValidation = false;
    // Presents without waiting for the display from the first frame on, so that frames run as
    // fast as they can. The Rendering panel can turn vsync back on.
    bool vsync = true;
    // Never shows the window, so that the tests that run the sandbox do not open windows over
    // whatever the user is doing.
    bool hiddenWindow = false;
    // The model to show, as typed: absolute, or relative to the working directory. Without one,
    // kDefaultModel is shown.
    std::optional<std::filesystem::path> modelPath;
};

std::optional<std::uint64_t> parseFrameCount(std::string_view text) {
    std::uint64_t value = 0;
    const char* const first = std::to_address(text.begin());
    const char* const last = std::to_address(text.end());
    const auto [parsedEnd, error] = std::from_chars(first, last, value);
    if (error != std::errc{} || parsedEnd != last || value == 0) {
        return std::nullopt;
    }
    return value;
}

// Logs what is wrong and returns nothing if the arguments are not understood.
std::optional<Options> parseOptions(std::span<char* const> args) {
    Options options;
    // The first argument is the program's own path.
    const auto rest = args.empty() ? args : args.subspan(1);
    for (auto it = rest.begin(); it != rest.end(); ++it) {
        const std::string_view arg = *it;
        if (arg == "--gpu-validation") {
            options.gpuValidation = true;
            continue;
        }
        if (arg == "--no-vsync") {
            options.vsync = false;
            continue;
        }
        if (arg == "--hidden") {
            options.hiddenWindow = true;
            continue;
        }
        if (!arg.starts_with("--") && !options.modelPath) {
            // Built from the narrow argument, as the C runtime passed it in the system's code
            // page, which is what std::filesystem::path reads a char string as.
            options.modelPath = std::filesystem::path{arg};
            continue;
        }
        if (arg != "--max-frames") {
            REAL_LOG_CRITICAL(Application,
                              "unexpected argument '{}'; usage: real_sandbox [model path] "
                              "[--max-frames <count>] [--gpu-validation] [--no-vsync] [--hidden]",
                              arg);
            return std::nullopt;
        }
        if (std::next(it) == rest.end()) {
            REAL_LOG_CRITICAL(Application, "--max-frames needs a frame count");
            return std::nullopt;
        }
        const std::string_view value = *++it;
        options.maxFrames = parseFrameCount(value);
        if (!options.maxFrames) {
            REAL_LOG_CRITICAL(Application, "--max-frames needs a positive whole number, not '{}'",
                              value);
            return std::nullopt;
        }
    }
    return options;
}

// Where to load the model from: the path given on the command line, or else kDefaultModel in the
// assets folder next to the executable, never the working directory, so that the sandbox finds it
// wherever it is started from. Logs why and returns nothing if that folder is unknown.
std::optional<std::filesystem::path> modelPath(const Options& options) {
    if (options.modelPath) {
        return options.modelPath;
    }
    const auto directory = real::platform::executableDirectory();
    if (!directory) {
        REAL_LOG_ERROR(Application, "could not find the default model: {}",
                       real::platform::toString(directory.error()));
        return std::nullopt;
    }
    return *directory / "assets" / kDefaultModel;
}

// Where the camera starts, and its pivot distance, as the camera panel's Reset goes back to them.
struct StartingCamera {
    real::render::Camera view;
    float pivotDistance = real::editor::EditorCamera::kDefaultPivotDistance;
};

// Without model bounds, the camera starts above and behind the cubes, looking down at them so that
// all of them are in view, with the pivot on the point it looks at, so that orbiting goes around
// the cubes. With them, it looks the same way, framed on the bounds in a window of pixelSize: the
// pivot at their centre and all of them in view.
StartingCamera startingCamera(const std::optional<real::editor::Bounds>& modelBounds,
                              glm::ivec2 pixelSize) {
    using real::editor::EditorCamera;
    const glm::vec3 overview{0.0F, 7.0F, 14.0F};
    const glm::vec3 overviewTarget{0.0F, 0.5F, -5.0F};
    const glm::vec3 viewDirection = glm::normalize(overviewTarget - overview);
    // A centimetre rather than the default decimetre, so that a model only centimetres across,
    // such as Avocado, is not cut by the near plane when the camera is framed on it or dollied up
    // to it. Reversed-Z keeps depth precise enough with it (docs/math-conventions.md).
    constexpr float kNearPlane = 0.01F;
    StartingCamera starting{
        .view = {.position = overview,
                 .orientation = glm::quatLookAt(viewDirection, glm::vec3{0.0F, 1.0F, 0.0F}),
                 .nearPlane = kNearPlane},
        .pivotDistance = glm::distance(overview, overviewTarget)};
    if (!modelBounds) {
        return starting;
    }
    const float aspectRatio =
        pixelSize.x > 0 && pixelSize.y > 0
            ? static_cast<float>(pixelSize.x) / static_cast<float>(pixelSize.y)
            : 1.0F;
    const real::editor::Framing framing =
        real::editor::frameBounds(*modelBounds, starting.view.verticalFieldOfView, aspectRatio);
    starting.pivotDistance = std::clamp(framing.pivotDistance, EditorCamera::kMinPivotDistance,
                                        EditorCamera::kMaxPivotDistance);
    starting.view.position = framing.pivot - (viewDirection * starting.pivotDistance);
    return starting;
}

// Startup and the main loop. Returns false if startup failed. Everything created here is
// destroyed in reverse order when it returns: the environments, the model, the scene, the
// renderer, the tool UI, the window, then the platform.
bool run(const Options& options) {
    auto platform = real::platform::Platform::create();
    if (!platform) {
        REAL_LOG_CRITICAL(Application, "could not start the platform: {}",
                          real::platform::toString(platform.error()));
        return false;
    }

    const auto window = platform->createWindow(
        {.title = "real-engine sandbox", .maximized = true, .hidden = options.hiddenWindow});
    if (!window) {
        REAL_LOG_CRITICAL(Application, "could not create the window: {}",
                          real::platform::toString(window.error()));
        return false;
    }

    auto ui = real::tool_ui::Context::create(*platform, *window);
    if (!ui) {
        REAL_LOG_CRITICAL(Application, "could not start the tool UI: {}",
                          real::tool_ui::toString(ui.error()));
        return false;
    }

    auto renderer = real::render::Renderer::create(
        *window, {.gpuBasedValidation = options.gpuValidation, .toolUi = true});
    if (!renderer) {
        REAL_LOG_CRITICAL(Application, "could not start the renderer: {}",
                          real::render::toString(renderer.error()));
        return false;
    }
    REAL_LOG_INFO(Application, "started");

    // Created after the renderer, so that its meshes are destroyed before it, as they must be.
    auto scene = createScene(*renderer);
    if (!scene) {
        return false;
    }

    // Failing to load the model leaves the rest of the scene to look at. Declared after the scene,
    // so that it is destroyed first, while the scene's drawables still point at it but are no
    // longer drawn.
    const std::optional<std::filesystem::path> path = modelPath(options);
    const std::optional<PlacedModel> model =
        path ? addModel(*renderer, *path, scene->drawables) : std::nullopt;

    // Failing to make one leaves it out of the Lighting panel. Like the scene, created after the
    // renderer, so that they are destroyed before it.
    Environments environments = createEnvironments(*renderer);
    EnvironmentSettings environmentSettings = defaultEnvironmentSettings(environments);

    const auto [startingView, startingPivotDistance] =
        startingCamera(model ? std::optional{model->bounds} : std::nullopt, window->pixelSize());
    real::editor::EditorCamera editorCamera{startingView, startingPivotDistance};
    real::editor::CameraDrag cameraDrag = real::editor::CameraDrag::None;
    Lighting lighting = defaultLighting();
    CubeSurface cubeSurface;
    real::render::ToneMapper toneMapper = real::render::FrameDesc{}.toneMapper;
    bool normalMapping = true;
    real::render::Shadows shadows;
    bool vsync = options.vsync;
    if (!vsync) {
        REAL_LOG_INFO(Application, "vsync off");
    }

    // A reason to stop ends the loop after the current frame finishes, never partway through it.
    real::FrameClock clock;
    real::FrameStats stats;
    // How long the previous frame's renderFrame() waited for the GPU and the display. That wait
    // ended before this frame began, so it lies inside this frame's frame time.
    std::chrono::nanoseconds previousWaitTime{0};
    std::chrono::nanoseconds runTime{0};
    std::uint64_t frameCount = 0;
    bool running = true;
    while (running) {
        const std::chrono::nanoseconds frameTime = clock.advance(std::chrono::steady_clock::now());
        runTime += frameTime;

        for (const auto& event : platform->pollEvents()) {
            if (std::holds_alternative<real::platform::QuitRequested>(event)) {
                REAL_LOG_INFO(Application, "quit requested");
                running = false;
            }
        }

        ui->beginFrame();
        const real::editor::InputOwnership ownership = arbitrateInput(*platform, cameraDrag);

        if (ownership.shortcuts && platform->input().wasPressed(real::platform::Key::Escape)) {
            REAL_LOG_INFO(Application, "Escape pressed");
            running = false;
        }

        // Steering first, so the camera panel shows where the camera was steered this frame and
        // an edit in it is what gets rendered.
        steerCamera(editorCamera, platform->input(), cameraDrag, ownership.wheelDollies,
                    window->windowSize().y, frameTime);

        // Panels dock to the window's edges; the scene stays visible in the middle.
        ImGui::DockSpaceOverViewport(0, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
        showCameraPanel(editorCamera, startingView, startingPivotDistance);
        showRenderingPanel(vsync, toneMapper, normalMapping, shadows);
        showLightingPanel(lighting, editorCamera, environmentSettings, environments);
        matchBrightness(*renderer, environments, environmentSettings);
        showMaterialPanel(cubeSurface);
        showStatsOverlay(stats.latest(), vsync);

        const float seconds = std::chrono::duration<float>(runTime).count();
        placeCubes(*scene, seconds);
        surfaceCubes(*scene, cubeSurface);
        if (model) {
            mapNormals(scene->drawables, *model, normalMapping);
        }
        // Over a dark blue, in linear colour, that is easy to tell apart from a window nothing
        // was presented to.
        const real::render::FrameDesc frame{
            .clearColor = {0.01F, 0.02F, 0.08F, 1.0F},
            .camera = editorCamera.camera(),
            .drawables = scene->drawables,
            .light = directionalLight(lighting),
            .ambient = ambientLight(lighting),
            .environment = chosenEnvironment(environments, environmentSettings),
            .environmentYaw = environmentSettings.yaw,
            .showEnvironment = environmentSettings.shown,
            .shadows = shadows,
            .toneMapper = toneMapper,
            .ui = ui->endFrame(),
            .vsync = vsync};
        const auto report = renderer->renderFrame(frame);
        if (!report) {
            REAL_LOG_CRITICAL(Application, "could not render a frame: {}",
                              real::render::toString(report.error()));
            return false;
        }
        stats.add(
            {.frameTime = frameTime, .waitTime = previousWaitTime, .gpuTime = report->gpuTime});
        previousWaitTime = report->waitTime;

        ++frameCount;
        if (options.maxFrames && frameCount >= *options.maxFrames) {
            REAL_LOG_INFO(Application, "reached the limit of {} frames", *options.maxFrames);
            running = false;
        }
    }

    // Puts the cursor back where it was if the loop ended while the camera was being steered.
    platform->endMouseCapture();

    // The run time ends where the last frame began, so it spans one frame fewer than were run.
    const auto averageFrameTime =
        frameCount > 1 ? runTime / static_cast<std::chrono::nanoseconds::rep>(frameCount - 1)
                       : std::chrono::nanoseconds{0};
    REAL_LOG_INFO(Application, "shutting down after {} frames in {:.3f} s, {:.3f} ms per frame",
                  frameCount, std::chrono::duration<double>(runTime).count(),
                  std::chrono::duration<double, std::milli>(averageFrameTime).count());
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
    const auto options = parseOptions(std::span(argv, static_cast<std::size_t>(argc)));
    if (!options) {
        return EXIT_FAILURE;
    }

    if (!run(*options)) {
        return EXIT_FAILURE;
    }
    REAL_LOG_INFO(Application, "shut down cleanly");
    return EXIT_SUCCESS;
}
