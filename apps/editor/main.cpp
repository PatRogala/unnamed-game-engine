#include "real/editor/camera_steering.hpp"
#include "real/editor/editor_camera.hpp"
#include "real/editor/environments.hpp"
#include "real/editor/error.hpp"
#include "real/editor/framing.hpp"
#include "real/editor/gizmo.hpp"
#include "real/editor/input_ownership.hpp"
#include "real/editor/inspector.hpp"
#include "real/editor/lighting.hpp"
#include "real/editor/lighting_panel.hpp"
#include "real/editor/model_cache.hpp"
#include "real/editor/outliner.hpp"
#include "real/editor/picking.hpp"
#include "real/editor/scene_file_names.hpp"
#include "real/editor/scene_shortcuts.hpp"
#include "real/editor/stats_overlay.hpp"
#include "real/frame_clock.hpp"
#include "real/frame_stats.hpp"
#include "real/io/utf8_path.hpp"
#include "real/log.hpp"
#include "real/platform/event.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/key.hpp"
#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"
#include "real/render/camera.hpp"
#include "real/render/renderer.hpp"
#include "real/scene/lighting.hpp"
#include "real/scene/scene.hpp"
#include "real/scene/scene_file.hpp"
#include "real/tool_ui/context.hpp"

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include <imgui.h>

namespace {

struct Options {
    // Stop after this many frames, as if the user had quit. Lets the smoke test run the whole
    // lifecycle without anyone closing the window.
    std::optional<std::uint64_t> maxFrames;
    // Never shows the window, so that the test that runs the editor does not open a window over
    // whatever the user is doing.
    bool hiddenWindow = false;
    // The scene file to open, and the models to add to the scene, as typed: absolute, or relative
    // to the working directory.
    std::optional<std::filesystem::path> scenePath;
    std::vector<std::filesystem::path> modelPaths;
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

constexpr std::string_view kUsage = "usage: real_editor [scene.scene.json] [model path...] "
                                    "[--max-frames <count>] [--hidden]";

// Logs what is wrong and returns nothing if the arguments are not understood.
std::optional<Options> parseOptions(std::span<char* const> args) {
    Options options;
    // The first argument is the program's own path.
    const auto rest = args.empty() ? args : args.subspan(1);
    for (auto it = rest.begin(); it != rest.end(); ++it) {
        const std::string_view arg = *it;
        if (arg == "--hidden") {
            options.hiddenWindow = true;
            continue;
        }
        if (!arg.starts_with("--")) {
            // Built from the narrow argument, as the C runtime passed it in the system's code
            // page, which is what std::filesystem::path reads a char string as.
            std::filesystem::path path{arg};
            if (!real::editor::isSceneFile(path)) {
                options.modelPaths.push_back(std::move(path));
                continue;
            }
            if (options.scenePath) {
                REAL_LOG_CRITICAL(
                    Application, "only one scene can be opened, not '{}' and '{}'; {}",
                    real::io::toUtf8(*options.scenePath), real::io::toUtf8(path), kUsage);
                return std::nullopt;
            }
            options.scenePath = std::move(path);
            continue;
        }
        if (arg != "--max-frames") {
            REAL_LOG_CRITICAL(Application, "unexpected argument '{}'; {}", arg, kUsage);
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

// Adds an object showing the model at path to the scene, placed by transform and named after the
// file's stem, and returns its ID. If the model cannot be loaded, the cache has logged why; no
// object is added, a message for the user saying so is added to messages instead, and the ID is
// kNoObject.
real::scene::ObjectId addModel(real::scene::Scene& scene, real::editor::ModelCache& models,
                               const std::filesystem::path& path, const glm::mat4& transform,
                               std::vector<std::string>& messages) {
    const auto model = models.load(path);
    if (!model) {
        messages.push_back(std::format("Could not load '{}': {}.", real::io::toUtf8(path),
                                       real::editor::toString(model.error())));
        return real::scene::kNoObject;
    }
    return scene.add(real::io::toUtf8(path.stem()), path, transform);
}

// The files chosen in file dialogs, acted on in the frame they arrive. Only one dialog is open at a
// time, so at most one of them is waiting.
struct ChosenFiles {
    // To add to the scene.
    std::vector<std::filesystem::path> models;
    // To open, replacing the scene.
    std::optional<std::filesystem::path> sceneToOpen;
    // To save the scene to, as the user typed it.
    std::optional<std::filesystem::path> sceneToSaveAs;
};

// Shows the operating system's dialog for choosing a glTF model over window, unless one is already
// open. The path of the file the user chooses is added to chosen during a later frame's
// pollEvents(); nothing is added if they cancel.
void chooseModel(real::platform::Platform& platform, const real::platform::Window& window,
                 ChosenFiles& chosen) {
    if (platform.isFileDialogOpen()) {
        return;
    }
    const std::array filters{
        real::platform::FileFilter{.name = "glTF models", .extensions = "gltf;glb"}};
    platform.showOpenFileDialog(window, filters,
                                [&chosen](std::optional<std::filesystem::path> path) {
                                    if (path) {
                                        chosen.models.push_back(std::move(*path));
                                    }
                                });
}

// The filter file dialogs for scene files offer.
const std::array kSceneFileFilters{
    real::platform::FileFilter{.name = "Scenes", .extensions = "scene.json"}};

// Shows the dialog for choosing a scene file to open, as chooseModel() does.
void chooseSceneToOpen(real::platform::Platform& platform, const real::platform::Window& window,
                       ChosenFiles& chosen) {
    if (platform.isFileDialogOpen()) {
        return;
    }
    platform.showOpenFileDialog(window, kSceneFileFilters,
                                [&chosen](std::optional<std::filesystem::path> path) {
                                    chosen.sceneToOpen = std::move(path);
                                });
}

// Shows the dialog for choosing where to save the scene, starting at its file if it has one, as
// chooseModel() does.
void chooseSceneToSaveAs(real::platform::Platform& platform, const real::platform::Window& window,
                         const std::optional<std::filesystem::path>& sceneFile,
                         ChosenFiles& chosen) {
    if (platform.isFileDialogOpen()) {
        return;
    }
    platform.showSaveFileDialog(window, kSceneFileFilters,
                                sceneFile.value_or(std::filesystem::path{}),
                                [&chosen](std::optional<std::filesystem::path> path) {
                                    chosen.sceneToSaveAs = std::move(path);
                                });
}

// Adds an object for each model in chosen, standing at pivot, where the user is looking, and
// selects the last one added; then empties chosen.
void addChosenModels(std::vector<std::filesystem::path>& chosen, const glm::vec3& pivot,
                     real::scene::Scene& scene, real::editor::ModelCache& models,
                     real::scene::ObjectId& selection, std::vector<std::string>& messages) {
    for (const std::filesystem::path& path : chosen) {
        const real::scene::ObjectId added =
            addModel(scene, models, path, glm::translate(glm::mat4{1.0F}, pivot), messages);
        if (added != real::scene::kNoObject) {
            selection = added;
        }
    }
    chosen.clear();
}

// Shows the editor's menu bar along the top of the window, and returns the File menu action chosen
// from it, or shortcut, the one pressed this frame, if none was. Actions that show a file dialog
// are greyed out while one is open.
real::editor::SceneShortcut showMenuBar(const real::platform::Platform& platform,
                                        real::editor::SceneShortcut shortcut) {
    using real::editor::SceneShortcut;
    SceneShortcut chosen = shortcut;
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            const bool noDialog = !platform.isFileDialogOpen();
            if (ImGui::MenuItem("New", "Ctrl+N")) {
                chosen = SceneShortcut::NewScene;
            }
            if (ImGui::MenuItem("Open...", "Ctrl+O", false, noDialog)) {
                chosen = SceneShortcut::OpenScene;
            }
            if (ImGui::MenuItem("Save", "Ctrl+S")) {
                chosen = SceneShortcut::SaveScene;
            }
            if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S", false, noDialog)) {
                chosen = SceneShortcut::SaveSceneAs;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Add model...", "Ctrl+I", false, noDialog)) {
                chosen = SceneShortcut::AddModel;
            }
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }
    return chosen;
}

// Shows the messages in a window in the middle of the screen until the user dismisses them, which
// empties messages. Blocks the rest of the tool UI and the scene while it is open, so that it is
// not missed. Call it between the tool UI's beginFrame() and endFrame().
void showMessages(std::vector<std::string>& messages) {
    if (messages.empty()) {
        return;
    }
    constexpr const char* kTitle = "Messages";
    if (!ImGui::IsPopupOpen(kTitle)) {
        ImGui::OpenPopup(kTitle);
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2{0.5F, 0.5F});
    if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    for (const std::string& message : messages) {
        ImGui::TextUnformatted(message.c_str());
    }
    ImGui::Spacing();
    if (ImGui::Button("OK") || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
        messages.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// How many times as wide as it is tall a window of pixelSize is; 1 for a minimized window.
float aspectRatioOf(glm::ivec2 pixelSize) {
    return pixelSize.x > 0 && pixelSize.y > 0
               ? static_cast<float>(pixelSize.x) / static_cast<float>(pixelSize.y)
               : 1.0F;
}

// Where the camera starts: looking down from above and in front of the scene, framed on its bounds
// in a window of pixelSize, with the pivot at their centre and all of them in view. An empty scene
// is looked at the same way, with the pivot at the origin.
real::editor::EditorCamera startingCamera(const std::optional<real::editor::Bounds>& bounds,
                                          glm::ivec2 pixelSize) {
    using real::editor::EditorCamera;
    const glm::vec3 viewDirection = glm::normalize(glm::vec3{0.0F, -1.0F, -2.0F});
    // A centimetre rather than the default decimetre, so that a model only centimetres across,
    // such as Avocado, is not cut by the near plane when the camera is framed on it or dollied up
    // to it. Reversed-Z keeps depth precise enough with it (docs/math-conventions.md).
    constexpr float kNearPlane = 0.01F;
    real::editor::Framing framing{.pivot = glm::vec3{0.0F},
                                  .pivotDistance = EditorCamera::kDefaultPivotDistance};
    if (bounds) {
        framing = real::editor::frameBounds(*bounds, real::render::Camera{}.verticalFieldOfView,
                                            aspectRatioOf(pixelSize));
    }
    const float pivotDistance = std::clamp(framing.pivotDistance, EditorCamera::kMinPivotDistance,
                                           EditorCamera::kMaxPivotDistance);
    const real::render::Camera view{.position = framing.pivot - (viewDirection * pivotDistance),
                                    .orientation =
                                        glm::quatLookAt(viewDirection, glm::vec3{0.0F, 1.0F, 0.0F}),
                                    .nearPlane = kNearPlane};
    return EditorCamera{view, pivotDistance};
}

// The scene being edited, the file it was opened from or last saved to, if any, and what the
// panels keep of it between frames.
struct EditedScene {
    real::scene::Scene scene;
    std::optional<std::filesystem::path> file;
    real::scene::ObjectId selection = real::scene::kNoObject;
    real::editor::InspectedTransform inspected;
    // What the Lighting panel's brightness sliders show while one is dragged.
    real::editor::EnvironmentBrightness editedBrightness;
};

// Loads the model of each of the scene's objects into the cache, adding a message for each file
// that cannot be loaded. Those objects stay in the scene, undrawn.
void loadSceneModels(const real::scene::Scene& scene, real::editor::ModelCache& models,
                     std::vector<std::string>& messages) {
    std::vector<std::filesystem::path> failed;
    for (const real::scene::SceneObject& object : scene.objects()) {
        if (std::ranges::contains(failed, object.model)) {
            continue;
        }
        if (const auto model = models.load(object.model); !model) {
            messages.push_back(std::format("Could not load '{}': {}.",
                                           real::io::toUtf8(object.model),
                                           real::editor::toString(model.error())));
            failed.push_back(object.model);
        }
    }
}

// Makes scene, from file, if it has one, the one being edited: its models are loaded, nothing is
// selected, the camera is framed on it in window, and the window's title names the file. A
// panorama the editor does not offer is dropped, with a message.
void replaceScene(EditedScene& edited, real::scene::Scene scene,
                  std::optional<std::filesystem::path> file, real::editor::ModelCache& models,
                  real::editor::EditorCamera& editorCamera, real::platform::Window& window,
                  std::vector<std::string>& messages) {
    if (auto message = real::editor::dropUnofferedPanorama(scene.lighting().environment)) {
        REAL_LOG_WARN(Application, "{}", *message);
        messages.push_back(std::move(*message));
    }
    loadSceneModels(scene, models, messages);
    const real::editor::EnvironmentBrightness brightness =
        real::editor::brightnessOf(scene.lighting().environment);
    edited = EditedScene{.scene = std::move(scene),
                         .file = std::move(file),
                         .selection = real::scene::kNoObject,
                         .inspected = {},
                         .editedBrightness = brightness};
    editorCamera =
        startingCamera(real::editor::sceneBounds(edited.scene, models), window.pixelSize());
    window.setTitle(real::editor::editorWindowTitle(edited.file));
}

// An empty scene with the default lighting, as the editor starts with.
real::scene::Scene newScene(const real::editor::Environments& environments) {
    real::scene::Scene scene;
    scene.lighting().environment = real::editor::defaultEnvironment(environments);
    return scene;
}

// Opens the scene file at path in place of the scene being edited, as replaceScene() does. If it
// cannot be read or is refused, a message says why and the scene being edited is untouched.
void openScene(EditedScene& edited, const std::filesystem::path& path,
               real::editor::ModelCache& models, real::editor::EditorCamera& editorCamera,
               real::platform::Window& window, std::vector<std::string>& messages) {
    auto loaded = real::scene::load(path);
    if (!loaded) {
        REAL_LOG_ERROR(Application, "could not open the scene '{}': {}: {}", real::io::toUtf8(path),
                       real::scene::toString(loaded.error().code), loaded.error().detail);
        messages.push_back(
            std::format("Could not open '{}': {}.", real::io::toUtf8(path), loaded.error().detail));
        return;
    }
    REAL_LOG_INFO(Application, "opened the scene '{}'", real::io::toUtf8(path));
    replaceScene(edited, std::move(*loaded), path, models, editorCamera, window, messages);
}

// Saves the scene being edited to the file at path, which then becomes its file, named in window's
// title. If it cannot be saved, a message says why and the scene keeps the file it had.
void saveScene(EditedScene& edited, const std::filesystem::path& path,
               real::platform::Window& window, std::vector<std::string>& messages) {
    if (const auto saved = real::scene::save(edited.scene, path); !saved) {
        REAL_LOG_ERROR(Application, "could not save the scene to '{}': {}: {}",
                       real::io::toUtf8(path), real::scene::toString(saved.error().code),
                       saved.error().detail);
        messages.push_back(
            std::format("Could not save '{}': {}.", real::io::toUtf8(path), saved.error().detail));
        return;
    }
    REAL_LOG_INFO(Application, "saved the scene to '{}'", real::io::toUtf8(path));
    edited.file = path;
    window.setTitle(real::editor::editorWindowTitle(edited.file));
}

// Frames the object with id, if there is one and its model is loaded, in a window of pixelSize:
// the camera moves, without turning, until all of it is in view.
void frameObject(real::editor::EditorCamera& editorCamera, const real::scene::Scene& scene,
                 const real::editor::ModelCache& models, real::scene::ObjectId id,
                 glm::ivec2 pixelSize) {
    const real::scene::SceneObject* object = scene.find(id);
    if (object == nullptr) {
        return;
    }
    const real::editor::CachedModel* model = models.find(object->model);
    if (model == nullptr) {
        return;
    }
    const std::array placed{
        real::editor::PlacedBox{.box = model->bounds, .transform = object->transform}};
    editorCamera.frame(real::editor::frameBounds(real::editor::boundsOf(placed),
                                                 editorCamera.camera().verticalFieldOfView,
                                                 aspectRatioOf(pixelSize)));
}

// Applies the editing shortcut pressed this frame, if any, to the selection. Adding a model and the
// File menu's actions need the platform, so applyFileAction() handles them.
void applyShortcut(real::editor::SceneShortcut shortcut, real::scene::Scene& scene,
                   real::scene::ObjectId& selection, real::editor::EditorCamera& editorCamera,
                   const real::editor::ModelCache& models, glm::ivec2 pixelSize) {
    using real::editor::SceneShortcut;
    switch (shortcut) {
    case SceneShortcut::DeleteSelection:
        scene.remove(selection);
        selection = real::scene::kNoObject;
        break;
    case SceneShortcut::DuplicateSelection:
        if (const real::scene::ObjectId copy = scene.duplicate(selection);
            copy != real::scene::kNoObject) {
            selection = copy;
        }
        break;
    case SceneShortcut::FrameSelection:
        frameObject(editorCamera, scene, models, selection, pixelSize);
        break;
    case SceneShortcut::NewScene:
    case SceneShortcut::OpenScene:
    case SceneShortcut::SaveScene:
    case SceneShortcut::SaveSceneAs:
    case SceneShortcut::AddModel:
    case SceneShortcut::None:
        break;
    }
}

// Starts the File menu action, or adding a model, chosen this frame, if any. Those that need a file
// chosen first show a dialog, unless one is already open, and finish in actOnChosenFiles(). Saving
// a scene that has no file is saving it as.
void applyFileAction(real::editor::SceneShortcut action, real::platform::Platform& platform,
                     real::platform::Window& window, EditedScene& edited, ChosenFiles& chosen,
                     real::editor::ModelCache& models,
                     const real::editor::Environments& environments,
                     real::editor::EditorCamera& editorCamera, std::vector<std::string>& messages) {
    using real::editor::SceneShortcut;
    switch (action) {
    case SceneShortcut::NewScene:
        replaceScene(edited, newScene(environments), std::nullopt, models, editorCamera, window,
                     messages);
        break;
    case SceneShortcut::OpenScene:
        chooseSceneToOpen(platform, window, chosen);
        break;
    case SceneShortcut::SaveScene:
        if (edited.file) {
            saveScene(edited, *edited.file, window, messages);
        } else {
            chooseSceneToSaveAs(platform, window, edited.file, chosen);
        }
        break;
    case SceneShortcut::SaveSceneAs:
        chooseSceneToSaveAs(platform, window, edited.file, chosen);
        break;
    case SceneShortcut::AddModel:
        chooseModel(platform, window, chosen);
        break;
    case SceneShortcut::DeleteSelection:
    case SceneShortcut::DuplicateSelection:
    case SceneShortcut::FrameSelection:
    case SceneShortcut::None:
        break;
    }
}

// Acts on the files chosen in a file dialog since the previous frame, then forgets them: adds the
// models, opens the scene, or saves the scene, under a name made to end in .scene.json.
void actOnChosenFiles(ChosenFiles& chosen, real::platform::Window& window, EditedScene& edited,
                      real::editor::ModelCache& models, real::editor::EditorCamera& editorCamera,
                      std::vector<std::string>& messages) {
    addChosenModels(chosen.models, editorCamera.pivot(), edited.scene, models, edited.selection,
                    messages);
    if (chosen.sceneToOpen) {
        openScene(edited, *chosen.sceneToOpen, models, editorCamera, window, messages);
        chosen.sceneToOpen.reset();
    }
    if (chosen.sceneToSaveAs) {
        saveScene(edited, real::editor::withSceneFileExtension(*chosen.sceneToSaveAs), window,
                  messages);
        chosen.sceneToSaveAs.reset();
    }
}

// Starts editing the scene the editor starts with: the scene file options name, or a new scene if
// they name none or it cannot be opened, with the models options name added at the origin.
void startEditing(const Options& options, EditedScene& edited, real::editor::ModelCache& models,
                  const real::editor::Environments& environments,
                  real::editor::EditorCamera& editorCamera, real::platform::Window& window,
                  std::vector<std::string>& messages) {
    replaceScene(edited, newScene(environments), std::nullopt, models, editorCamera, window,
                 messages);
    if (options.scenePath) {
        openScene(edited, *options.scenePath, models, editorCamera, window, messages);
    }
    if (options.modelPaths.empty()) {
        return;
    }
    for (const std::filesystem::path& path : options.modelPaths) {
        addModel(edited.scene, models, path, glm::mat4{1.0F}, messages);
    }
    editorCamera =
        startingCamera(real::editor::sceneBounds(edited.scene, models), window.pixelSize());
}

// Startup and the main loop. Returns false if startup failed. Everything created here is
// destroyed in reverse order when it returns: the scene's models, the environments, the renderer,
// the tool UI, the window, then the platform.
bool run(const Options& options) {
    auto platform = real::platform::Platform::create();
    if (!platform) {
        REAL_LOG_CRITICAL(Application, "could not start the platform: {}",
                          real::platform::toString(platform.error()));
        return false;
    }

    auto window = platform->createWindow({.title = real::editor::editorWindowTitle(std::nullopt),
                                          .maximized = true,
                                          .hidden = options.hiddenWindow});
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

    auto renderer = real::render::Renderer::create(*window, {.toolUi = true});
    if (!renderer) {
        REAL_LOG_CRITICAL(Application, "could not start the renderer: {}",
                          real::render::toString(renderer.error()));
        return false;
    }
    REAL_LOG_INFO(Application, "started");

    // Failing to make one leaves it out of the Lighting panel. Created after the renderer, so that
    // they are destroyed before it.
    real::editor::Environments environments = real::editor::createEnvironments(*renderer);
    // Also created after the renderer, so that the models' meshes and textures are destroyed
    // before it, as they must be.
    real::editor::ModelCache models{[&renderer](const std::filesystem::path& path) {
        return real::editor::loadCachedModel(*renderer, path);
    }};

    std::vector<std::string> messages;
    real::editor::EditorCamera editorCamera = startingCamera(std::nullopt, window->pixelSize());
    EditedScene edited;
    startEditing(options, edited, models, environments, editorCamera, *window, messages);
    ChosenFiles chosen;

    real::editor::CameraDrag cameraDrag = real::editor::CameraDrag::None;
    real::editor::Gizmo gizmo;
    real::editor::GizmoSettings gizmoSettings;
    constexpr bool kVsync = true;

    // Refilled every frame from the scene, keeping its memory.
    std::vector<real::render::Drawable> drawables;
    // A reason to stop ends the loop after the current frame finishes, never partway through it.
    real::FrameClock clock;
    real::FrameStats stats;
    // How long the previous frame's renderFrame() waited for the GPU and the display. That wait
    // ended before this frame began, so it lies inside this frame's frame time.
    std::chrono::nanoseconds previousWaitTime{0};
    std::uint64_t frameCount = 0;
    bool running = true;
    while (running) {
        const std::chrono::nanoseconds frameTime = clock.advance(std::chrono::steady_clock::now());

        for (const auto& event : platform->pollEvents()) {
            if (std::holds_alternative<real::platform::QuitRequested>(event)) {
                REAL_LOG_INFO(Application, "quit requested");
                running = false;
            }
        }
        actOnChosenFiles(chosen, *window, edited, models, editorCamera, messages);

        ui->beginFrame();
        const real::platform::InputState& input = platform->input();
        const real::editor::InputOwnership ownership =
            real::editor::arbitrateInput(*platform, cameraDrag, gizmo.mouse());
        real::editor::steerCamera(editorCamera, input, cameraDrag, ownership.wheelDollies,
                                  window->windowSize().y, frameTime);
        const real::editor::SceneShortcut shortcut =
            real::editor::sceneShortcut(input, ownership.shortcuts);
        applyShortcut(shortcut, edited.scene, edited.selection, editorCamera, models,
                      window->pixelSize());
        if (const auto operation =
                real::editor::gizmoOperationShortcut(input, ownership.shortcuts)) {
            gizmoSettings.operation = *operation;
        }

        applyFileAction(showMenuBar(*platform, shortcut), *platform, *window, edited, chosen,
                        models, environments, editorCamera, messages);
        // Panels dock to the window's edges, below the menu bar; the scene stays visible in the
        // middle.
        ImGui::DockSpaceOverViewport(0, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
        real::editor::showOutliner(edited.scene, edited.selection);
        real::editor::showInspector(edited.scene, edited.selection, edited.inspected);
        real::editor::showLightingPanel(edited.scene.lighting(), edited.editedBrightness,
                                        environments);
        real::editor::matchBrightness(*renderer, environments, edited.scene.lighting().environment,
                                      edited.editedBrightness);
        real::editor::showStatsOverlay(stats.latest(), kVsync);
        real::editor::showGizmoPanel(gizmoSettings);
        // After the panels, so that an edit in the inspector this frame is where the gizmo is
        // drawn.
        const bool snapping = input.isHeld(real::platform::Key::LeftCtrl) ||
                              input.isHeld(real::platform::Key::RightCtrl);
        gizmo.show(edited.scene, edited.selection, editorCamera.camera(),
                   aspectRatioOf(window->pixelSize()), gizmoSettings, ownership.gizmo, snapping);
        showMessages(messages);

        real::editor::sceneDrawables(edited.scene, models, edited.selection, drawables);
        // A click picks the object under the cursor; the renderer answers a frame or two later.
        const std::optional<glm::ivec2> pick =
            ownership.picks ? real::editor::pixelAt(platform->input().mousePosition(),
                                                    window->windowSize(), window->pixelSize())
                            : std::nullopt;
        // Over a dark blue, in linear colour, that is easy to tell apart from a window nothing
        // was presented to.
        const real::scene::Lighting& lighting = edited.scene.lighting();
        // The camera is seen through at the exposure that suits the scene's lighting.
        real::render::Camera camera = editorCamera.camera();
        camera.ev100 = lighting.ev100;
        const real::render::FrameDesc frame{
            .clearColor = {0.01F, 0.02F, 0.08F, 1.0F},
            .camera = camera,
            .drawables = drawables,
            .light = real::editor::directionalLight(lighting.light),
            .ambient = real::editor::ambientLight(lighting.ambient),
            .environment = real::editor::chosenEnvironment(environments, lighting.environment),
            .environmentYaw = lighting.environment.yaw,
            .showEnvironment = lighting.environment.shown,
            .ui = ui->endFrame(),
            .vsync = kVsync,
            .pick = pick};
        const auto report = renderer->renderFrame(frame);
        if (!report) {
            REAL_LOG_CRITICAL(Application, "could not render a frame: {}",
                              real::render::toString(report.error()));
            return false;
        }
        if (report->pickedObject) {
            edited.selection = real::editor::pickedSelection(edited.scene, *report->pickedObject);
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
    REAL_LOG_INFO(Application, "shutting down after {} frames", frameCount);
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
