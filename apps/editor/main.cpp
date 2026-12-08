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
    // The models to add to the scene, as typed: absolute, or relative to the working directory.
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
            options.modelPaths.emplace_back(arg);
            continue;
        }
        if (arg != "--max-frames") {
            REAL_LOG_CRITICAL(Application,
                              "unexpected argument '{}'; usage: real_editor [model path...] "
                              "[--max-frames <count>] [--hidden]",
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

// Shows the operating system's dialog for choosing a glTF model over window, unless one is already
// open. The path of the file the user chooses is added to chosen during a later frame's
// pollEvents(); nothing is added if they cancel.
void chooseModel(real::platform::Platform& platform, const real::platform::Window& window,
                 std::vector<std::filesystem::path>& chosen) {
    if (platform.isFileDialogOpen()) {
        return;
    }
    const std::array filters{
        real::platform::FileFilter{.name = "glTF models", .extensions = "gltf;glb"}};
    platform.showOpenFileDialog(window, filters,
                                [&chosen](std::optional<std::filesystem::path> path) {
                                    if (path) {
                                        chosen.push_back(std::move(*path));
                                    }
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

// Shows the editor's menu bar along the top of the window. Choosing "Add model" from it, or
// addModelPressed, opens the file dialog for adding a model, unless one is already open.
void showMenuBar(real::platform::Platform& platform, const real::platform::Window& window,
                 bool addModelPressed, std::vector<std::filesystem::path>& chosenModels) {
    bool addModel = addModelPressed;
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            addModel |=
                ImGui::MenuItem("Add model...", "Ctrl+O", false, !platform.isFileDialogOpen());
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }
    if (addModel) {
        chooseModel(platform, window, chosenModels);
    }
}

// Shows the messages in a window in the middle of the screen until the user dismisses them, which
// empties messages. Blocks the rest of the tool UI and the scene while it is open, so that it is
// not missed. Call it between the tool UI's beginFrame() and endFrame().
void showMessages(std::vector<std::string>& messages) {
    if (messages.empty()) {
        return;
    }
    constexpr const char* kTitle = "Could not load models";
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

// Applies the editing shortcut pressed this frame, if any, to the selection. Adding a model needs
// the platform, so run() handles it.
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
    case SceneShortcut::AddModel:
    case SceneShortcut::None:
        break;
    }
}

// Startup and the main loop. Returns false if startup failed. Everything created here is
// destroyed in reverse order when it returns: the environments, the scene's models, the renderer,
// the tool UI, the window, then the platform.
bool run(const Options& options) {
    auto platform = real::platform::Platform::create();
    if (!platform) {
        REAL_LOG_CRITICAL(Application, "could not start the platform: {}",
                          real::platform::toString(platform.error()));
        return false;
    }

    const auto window = platform->createWindow(
        {.title = "real-engine editor", .maximized = true, .hidden = options.hiddenWindow});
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

    // Created after the renderer, so that the models' meshes and textures are destroyed before it,
    // as they must be.
    real::editor::ModelCache models{[&renderer](const std::filesystem::path& path) {
        return real::editor::loadCachedModel(*renderer, path);
    }};
    real::scene::Scene scene;
    std::vector<std::string> messages;
    for (const std::filesystem::path& path : options.modelPaths) {
        addModel(scene, models, path, glm::mat4{1.0F}, messages);
    }
    // The models chosen in the file dialog, added to the scene in the frame they arrive.
    std::vector<std::filesystem::path> chosenModels;

    // Failing to make one leaves it out of the Lighting panel. Like the models, created after the
    // renderer, so that they are destroyed before it.
    real::editor::Environments environments = real::editor::createEnvironments(*renderer);
    scene.lighting().environment = real::editor::defaultEnvironment(environments);
    // What the Lighting panel's brightness sliders show while one is dragged.
    real::editor::EnvironmentBrightness editedBrightness =
        real::editor::brightnessOf(scene.lighting().environment);

    real::editor::EditorCamera editorCamera =
        startingCamera(real::editor::sceneBounds(scene, models), window->pixelSize());
    real::editor::CameraDrag cameraDrag = real::editor::CameraDrag::None;
    real::scene::ObjectId selection = real::scene::kNoObject;
    real::editor::InspectedTransform inspected;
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
        addChosenModels(chosenModels, editorCamera.pivot(), scene, models, selection, messages);

        ui->beginFrame();
        const real::platform::InputState& input = platform->input();
        const real::editor::InputOwnership ownership =
            real::editor::arbitrateInput(*platform, cameraDrag, gizmo.mouse());
        real::editor::steerCamera(editorCamera, input, cameraDrag, ownership.wheelDollies,
                                  window->windowSize().y, frameTime);
        const real::editor::SceneShortcut shortcut =
            real::editor::sceneShortcut(input, ownership.shortcuts);
        applyShortcut(shortcut, scene, selection, editorCamera, models, window->pixelSize());
        if (const auto operation =
                real::editor::gizmoOperationShortcut(input, ownership.shortcuts)) {
            gizmoSettings.operation = *operation;
        }

        showMenuBar(*platform, *window, shortcut == real::editor::SceneShortcut::AddModel,
                    chosenModels);
        // Panels dock to the window's edges, below the menu bar; the scene stays visible in the
        // middle.
        ImGui::DockSpaceOverViewport(0, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
        real::editor::showOutliner(scene, selection);
        real::editor::showInspector(scene, selection, inspected);
        real::editor::showLightingPanel(scene.lighting(), editedBrightness, environments);
        real::editor::matchBrightness(*renderer, environments, scene.lighting().environment,
                                      editedBrightness);
        real::editor::showStatsOverlay(stats.latest(), kVsync);
        real::editor::showGizmoPanel(gizmoSettings);
        // After the panels, so that an edit in the inspector this frame is where the gizmo is
        // drawn.
        const bool snapping = input.isHeld(real::platform::Key::LeftCtrl) ||
                              input.isHeld(real::platform::Key::RightCtrl);
        gizmo.show(scene, selection, editorCamera.camera(), aspectRatioOf(window->pixelSize()),
                   gizmoSettings, ownership.gizmo, snapping);
        showMessages(messages);

        real::editor::sceneDrawables(scene, models, selection, drawables);
        // A click picks the object under the cursor; the renderer answers a frame or two later.
        const std::optional<glm::ivec2> pick =
            ownership.picks ? real::editor::pixelAt(platform->input().mousePosition(),
                                                    window->windowSize(), window->pixelSize())
                            : std::nullopt;
        // Over a dark blue, in linear colour, that is easy to tell apart from a window nothing
        // was presented to.
        const real::scene::Lighting& lighting = scene.lighting();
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
            selection = real::editor::pickedSelection(scene, *report->pickedObject);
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
