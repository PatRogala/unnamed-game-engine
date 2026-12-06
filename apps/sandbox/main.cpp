#include "real/frame_clock.hpp"
#include "real/log.hpp"
#include "real/platform/event.hpp"
#include "real/platform/key.hpp"
#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"
#include "real/render/renderer.hpp"
#include "real/tool_ui/context.hpp"

#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <variant>

#include <imgui.h>

namespace {

// One square face of a cube, as two triangles: centred on centre, spanned by the half-edges
// across and up. across x up must point out of the cube, so that the corners run
// counterclockwise seen from outside and the face is a front face only from there.
std::array<real::render::Triangle, 2> cubeFace(glm::vec3 centre, glm::vec3 across, glm::vec3 up,
                                               glm::vec4 color) {
    const real::render::Vertex bottomLeft{.position = centre - across - up, .color = color};
    const real::render::Vertex bottomRight{.position = centre + across - up, .color = color};
    const real::render::Vertex topRight{.position = centre + across + up, .color = color};
    const real::render::Vertex topLeft{.position = centre - across + up, .color = color};
    return {{{.corners = {{bottomLeft, bottomRight, topRight}}},
             {.corners = {{bottomLeft, topRight, topLeft}}}}};
}

// A cube one metre across, centred on its local origin, with a different colour on each face so
// that which way it turns can be seen.
std::array<real::render::Triangle, 12> makeCube() {
    constexpr float kHalf = 0.5F;
    const glm::vec3 x{kHalf, 0.0F, 0.0F};
    const glm::vec3 y{0.0F, kHalf, 0.0F};
    const glm::vec3 z{0.0F, 0.0F, kHalf};
    // Each face's across x up is its outward normal: y x z = +x, z x y = -x, and so on.
    const std::array faces{
        cubeFace(x, y, z, {0.8F, 0.1F, 0.1F, 1.0F}),  // +X red
        cubeFace(-x, z, y, {0.1F, 0.8F, 0.8F, 1.0F}), // -X cyan
        cubeFace(y, z, x, {0.1F, 0.8F, 0.1F, 1.0F}),  // +Y green
        cubeFace(-y, x, z, {0.8F, 0.1F, 0.8F, 1.0F}), // -Y magenta
        cubeFace(z, x, y, {0.1F, 0.1F, 0.8F, 1.0F}),  // +Z blue
        cubeFace(-z, y, x, {0.8F, 0.8F, 0.1F, 1.0F}), // -Z yellow
    };
    std::array<real::render::Triangle, 12> triangles{};
    for (std::size_t face = 0; face < faces.size(); ++face) {
        triangles.at(face * 2) = faces.at(face).at(0);
        triangles.at((face * 2) + 1) = faces.at(face).at(1);
    }
    return triangles;
}

struct Options {
    // Stop after this many frames, as if the user had quit. Lets the smoke test run the whole
    // lifecycle without anyone closing the window.
    std::optional<std::uint64_t> maxFrames;
    // Has the GPU validate shader resource accesses too; much slower. Needs a build with
    // assertions enabled.
    bool gpuValidation = false;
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
        if (arg != "--max-frames") {
            REAL_LOG_CRITICAL(Application,
                              "unknown argument '{}'; usage: real_sandbox "
                              "[--max-frames <count>] [--gpu-validation]",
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

// Startup and the main loop. Returns false if startup failed. Everything created here is
// destroyed in reverse order when it returns: the renderer, the tool UI, the window, then the
// platform.
bool run(const Options& options) {
    auto platform = real::platform::Platform::create();
    if (!platform) {
        REAL_LOG_CRITICAL(Application, "could not start the platform: {}",
                          real::platform::toString(platform.error()));
        return false;
    }

    const auto window = platform->createWindow({.title = "real-engine sandbox"});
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

    // A cube at the world's origin, seen from slightly above and in front of it. A convex shape
    // needs no depth buffer: back faces are culled, and no two front faces overlap.
    const std::array cube = makeCube();
    const glm::vec3 cameraPosition{0.0F, 1.5F, 4.0F};
    const real::render::Camera camera{
        .position = cameraPosition,
        .orientation =
            glm::quatLookAt(glm::normalize(-cameraPosition), glm::vec3{0.0F, 1.0F, 0.0F})};
    // How fast the cube turns about +Y, counterclockwise seen from above.
    const float turnRate = glm::radians(45.0F); // per second

    // A reason to stop ends the loop after the current frame finishes, never partway through it.
    real::FrameClock clock;
    std::chrono::nanoseconds runTime{0};
    std::uint64_t frameCount = 0;
    bool running = true;
    while (running) {
        runTime += clock.advance(std::chrono::steady_clock::now());

        for (const auto& event : platform->pollEvents()) {
            if (std::holds_alternative<real::platform::QuitRequested>(event)) {
                REAL_LOG_INFO(Application, "quit requested");
                running = false;
            }
        }

        if (platform->input().wasPressed(real::platform::Key::Escape)) {
            REAL_LOG_INFO(Application, "Escape pressed");
            running = false;
        }

        ui->beginFrame();
        // Panels dock to the window's edges; the scene stays visible in the middle.
        ImGui::DockSpaceOverViewport(0, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
        ImGui::ShowDemoWindow();

        const float angle = std::chrono::duration<float>(runTime).count() * turnRate;
        const std::array drawables{real::render::Drawable{
            .triangles = cube,
            .transform = glm::rotate(glm::mat4{1.0F}, angle, glm::vec3{0.0F, 1.0F, 0.0F})}};
        // Over a dark blue, in linear colour, that is easy to tell apart from a window nothing
        // was presented to.
        const real::render::FrameDesc frame{.clearColor = {0.01F, 0.02F, 0.08F, 1.0F},
                                            .camera = camera,
                                            .drawables = drawables,
                                            .ui = ui->endFrame()};
        if (auto rendered = renderer->renderFrame(frame); !rendered) {
            REAL_LOG_CRITICAL(Application, "could not render a frame: {}",
                              real::render::toString(rendered.error()));
            return false;
        }

        ++frameCount;
        if (options.maxFrames && frameCount >= *options.maxFrames) {
            REAL_LOG_INFO(Application, "reached the limit of {} frames", *options.maxFrames);
            running = false;
        }
    }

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
