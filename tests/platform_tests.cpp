#include "real/platform/event.hpp"
#include "real/platform/key.hpp"
#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"

#include <SDL3/SDL.h>
#include <catch2/catch_test_macros.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "../src/platform/file_dialog.hpp"
#include "../src/platform/sdl_access.hpp"

// These tests create a real platform and window, but on SDL's offscreen video driver, which
// needs no display or GPU, so they also run on CI machines.

namespace {

real::platform::Platform createPlatform(const char* videoDriver) {
    REQUIRE(SDL_SetHint(SDL_HINT_VIDEO_DRIVER, videoDriver));
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    return std::move(*platform);
}

real::platform::Platform createOffscreenPlatform() {
    return createPlatform("offscreen");
}

// SDL's dummy video driver also needs no display, and unlike the offscreen driver it supports
// SDL's relative mouse mode, which mouse capture is built on.
real::platform::Platform createDummyPlatform() {
    return createPlatform("dummy");
}

void pushEvent(SDL_Event event) {
    REQUIRE(SDL_PushEvent(&event));
}

SDL_Event keyEvent(SDL_Scancode scancode, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = scancode;
    event.key.down = down;
    return event;
}

const std::array<real::platform::FileFilter, 1> kModelFilters{
    real::platform::FileFilter{.name = "glTF models", .extensions = "gltf;glb"}};

// Every answer a file dialog delivered, and on which thread.
struct DeliveredAnswers {
    std::vector<std::optional<std::filesystem::path>> paths;
    std::vector<std::thread::id> threads;

    [[nodiscard]] real::platform::FileChosen receiver() {
        return [this](std::optional<std::filesystem::path> path) {
            paths.push_back(std::move(path));
            threads.push_back(std::this_thread::get_id());
        };
    }
};

// Begins waiting for a file dialog over window without showing one; the test answers it in
// SDL's place with answerFrom().
void* awaitFileDialog(real::platform::Platform& platform, const real::platform::Window& window,
                      DeliveredAnswers& delivered) {
    return real::platform::detail::SdlAccess::awaitFileDialog(platform, window, kModelFilters,
                                                              delivered.receiver());
}

// Answers the dialog with files, a list ending in null, as SDL does: from a thread of its own.
void answerFrom(void* userdata, const char* const* files) {
    std::thread{[userdata, files] {
        real::platform::detail::answerFileDialog(userdata, files, 0);
    }}.join();
}

} // namespace

TEST_CASE("A window has the window size it was created with", "[platform]") {
    auto platform = createOffscreenPlatform();

    const auto window = platform.createWindow({.title = "test", .windowSize = {320, 240}});

    REQUIRE(window.has_value());
    CHECK(window->windowSize() == glm::ivec2{320, 240});
    // The offscreen driver has no display scaling, so the pixel size equals the window size.
    CHECK(window->pixelSize() == glm::ivec2{320, 240});
}

TEST_CASE("A window's title is the one it was created with until it is given another",
          "[platform]") {
    auto platform = createOffscreenPlatform();

    auto window = platform.createWindow({.title = "test"});

    REQUIRE(window.has_value());
    CHECK(window->title() == "test");
    window->setTitle("Crate.scene.json - real-engine editor");
    CHECK(window->title() == "Crate.scene.json - real-engine editor");
}

TEST_CASE("A window without an operating-system window has no native handle", "[platform]") {
    auto platform = createOffscreenPlatform();

    const auto window = platform.createWindow({.title = "test"});

    REQUIRE(window.has_value());
    CHECK(window->nativeHandle() == nullptr);
}

TEST_CASE("A key event from the operating system reaches the input state", "[platform]") {
    auto platform = createOffscreenPlatform();

    pushEvent(keyEvent(SDL_SCANCODE_W, true));
    const auto events = platform.pollEvents();

    CHECK(events.empty());
    CHECK(platform.input().wasPressed(real::platform::Key::W));
    CHECK(platform.input().isHeld(real::platform::Key::W));

    pushEvent(keyEvent(SDL_SCANCODE_W, false));
    (void)platform.pollEvents();

    CHECK(platform.input().wasReleased(real::platform::Key::W));
    CHECK_FALSE(platform.input().isHeld(real::platform::Key::W));
}

TEST_CASE("A repeated key event does not press the key again", "[platform]") {
    auto platform = createOffscreenPlatform();
    pushEvent(keyEvent(SDL_SCANCODE_A, true));
    (void)platform.pollEvents();

    SDL_Event repeat = keyEvent(SDL_SCANCODE_A, true);
    repeat.key.repeat = true;
    pushEvent(repeat);
    (void)platform.pollEvents();

    CHECK(platform.input().isHeld(real::platform::Key::A));
    CHECK_FALSE(platform.input().wasPressed(real::platform::Key::A));
}

TEST_CASE("Mouse events from the operating system reach the input state", "[platform]") {
    auto platform = createOffscreenPlatform();

    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.x = 40.0F;
    motion.motion.y = 30.0F;
    motion.motion.xrel = 4.0F;
    motion.motion.yrel = -3.0F;
    pushEvent(motion);

    SDL_Event button{};
    button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    button.button.button = SDL_BUTTON_LEFT;
    button.button.down = true;
    pushEvent(button);

    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.y = -2.0F;
    wheel.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    pushEvent(wheel);

    (void)platform.pollEvents();

    const auto& input = platform.input();
    CHECK(input.mousePosition() == glm::vec2{40.0F, 30.0F});
    CHECK(input.mouseDelta() == glm::vec2{4.0F, -3.0F});
    CHECK(input.wasPressed(real::platform::MouseButton::Left));
    CHECK(input.wheelDelta() == 2.0F);
}

TEST_CASE("A quit from the operating system becomes a quit request", "[platform]") {
    auto platform = createOffscreenPlatform();
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    pushEvent(quit);

    const auto events = platform.pollEvents();

    CHECK(std::ranges::any_of(events, [](const real::platform::Event& event) {
        return std::holds_alternative<real::platform::QuitRequested>(event);
    }));
}

namespace {

SDL_Event mouseMotionEvent(glm::vec2 position, glm::vec2 delta) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = position.x;
    event.motion.y = position.y;
    event.motion.xrel = delta.x;
    event.motion.yrel = delta.y;
    return event;
}

} // namespace

TEST_CASE("Mouse capture holds the mouse position and keeps reporting its motion", "[platform]") {
    auto platform = createDummyPlatform();
    const auto window = platform.createWindow({.title = "test"});
    REQUIRE(window.has_value());
    pushEvent(mouseMotionEvent({40.0F, 30.0F}, {0.0F, 0.0F}));
    (void)platform.pollEvents();

    REQUIRE(platform.beginMouseCapture().has_value());
    CHECK(platform.input().isMouseCaptured());

    pushEvent(mouseMotionEvent({90.0F, 70.0F}, {50.0F, 40.0F}));
    (void)platform.pollEvents();
    CHECK(platform.input().isMouseCaptured());
    CHECK(platform.input().mousePosition() == glm::vec2{40.0F, 30.0F});
    CHECK(platform.input().mouseDelta() == glm::vec2{50.0F, 40.0F});

    platform.endMouseCapture();
    CHECK_FALSE(platform.input().isMouseCaptured());
    (void)platform.pollEvents();
    CHECK_FALSE(platform.input().isMouseCaptured());
    CHECK(platform.input().mousePosition() == glm::vec2{40.0F, 30.0F});
}

TEST_CASE("Beginning or ending mouse capture a second time changes nothing", "[platform]") {
    auto platform = createDummyPlatform();
    const auto window = platform.createWindow({.title = "test"});
    REQUIRE(window.has_value());

    platform.endMouseCapture();
    CHECK_FALSE(platform.input().isMouseCaptured());

    REQUIRE(platform.beginMouseCapture().has_value());
    REQUIRE(platform.beginMouseCapture().has_value());
    CHECK(platform.input().isMouseCaptured());

    platform.endMouseCapture();
    platform.endMouseCapture();
    CHECK_FALSE(platform.input().isMouseCaptured());
}

TEST_CASE("Mouse capture ends when the window loses focus", "[platform]") {
    auto platform = createDummyPlatform();
    const auto window = platform.createWindow({.title = "test"});
    REQUIRE(window.has_value());
    pushEvent(mouseMotionEvent({40.0F, 30.0F}, {0.0F, 0.0F}));
    (void)platform.pollEvents();
    REQUIRE(platform.beginMouseCapture().has_value());

    pushEvent(mouseMotionEvent({60.0F, 30.0F}, {20.0F, 0.0F}));
    SDL_Event focusLost{};
    focusLost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    pushEvent(focusLost);
    (void)platform.pollEvents();

    CHECK_FALSE(platform.input().isMouseCaptured());
    CHECK(platform.input().mouseDelta() == glm::vec2{20.0F, 0.0F});
    CHECK(platform.input().mousePosition() == glm::vec2{40.0F, 30.0F});
}

TEST_CASE("The executable directory is the folder the running executable is in", "[platform]") {
    const auto directory = real::platform::executableDirectory();

    REQUIRE(directory.has_value());
    REQUIRE(directory->is_absolute());
    REQUIRE(std::filesystem::is_regular_file(*directory / "real_engine_tests.exe"));
}

TEST_CASE("The file chosen in an open-file dialog reaches the thread polling events",
          "[platform][file_dialog]") {
    auto platform = createOffscreenPlatform();
    const auto window = platform.createWindow({.title = "test"});
    REQUIRE(window.has_value());
    DeliveredAnswers delivered;
    void* const userdata = awaitFileDialog(platform, *window, delivered);

    (void)platform.pollEvents();
    CHECK(platform.isFileDialogOpen());
    CHECK(delivered.paths.empty());

    // A file named with letters outside ASCII, in UTF-8, as SDL hands over paths.
    const std::array<const char*, 2> files{"C:/models/\xC5\x81\xC3\xB3"
                                           "d\xC5\xBA.glb",
                                           nullptr};
    answerFrom(userdata, files.data());
    (void)platform.pollEvents();

    CHECK_FALSE(platform.isFileDialogOpen());
    REQUIRE(delivered.paths.size() == 1);
    CHECK(delivered.paths.front() == std::filesystem::path{u8"C:/models/\u0141\u00F3d\u017A.glb"});
    CHECK(delivered.threads.front() == std::this_thread::get_id());

    (void)platform.pollEvents();
    CHECK(delivered.paths.size() == 1);
}

TEST_CASE("A cancelled or failed open-file dialog delivers no file", "[platform][file_dialog]") {
    auto platform = createOffscreenPlatform();
    const auto window = platform.createWindow({.title = "test"});
    REQUIRE(window.has_value());
    DeliveredAnswers delivered;

    const std::array<const char*, 1> noFiles{nullptr};
    answerFrom(awaitFileDialog(platform, *window, delivered), noFiles.data());
    (void)platform.pollEvents();
    // SDL answers a dialog that failed with no list at all.
    answerFrom(awaitFileDialog(platform, *window, delivered), nullptr);
    (void)platform.pollEvents();

    CHECK_FALSE(platform.isFileDialogOpen());
    REQUIRE(delivered.paths.size() == 2);
    CHECK_FALSE(delivered.paths.at(0).has_value());
    CHECK_FALSE(delivered.paths.at(1).has_value());
}

TEST_CASE("An open-file dialog's answer is dropped once its window is destroyed",
          "[platform][file_dialog]") {
    auto platform = createOffscreenPlatform();
    DeliveredAnswers delivered;
    void* userdata = nullptr;
    {
        const auto window = platform.createWindow({.title = "test"});
        REQUIRE(window.has_value());
        userdata = awaitFileDialog(platform, *window, delivered);
    }

    const std::array<const char*, 2> files{"C:/models/BoomBox.glb", nullptr};
    answerFrom(userdata, files.data());
    (void)platform.pollEvents();

    CHECK_FALSE(platform.isFileDialogOpen());
    CHECK(delivered.paths.empty());
}

TEST_CASE("An open-file dialog may be answered after the platform is destroyed",
          "[platform][file_dialog]") {
    DeliveredAnswers delivered;
    void* userdata = nullptr;
    {
        auto platform = createOffscreenPlatform();
        const auto window = platform.createWindow({.title = "test"});
        REQUIRE(window.has_value());
        userdata = awaitFileDialog(platform, *window, delivered);
    }

    const std::array<const char*, 2> files{"C:/models/BoomBox.glb", nullptr};
    answerFrom(userdata, files.data());

    CHECK(delivered.paths.empty());
}

TEST_CASE("A save-file dialog starts where it was suggested, in UTF-8", "[platform][file_dialog]") {
    const real::platform::detail::FileDialogAnswer answer{
        kModelFilters, std::filesystem::path{u8"C:/scenes/\u0141\u00F3d\u017A.scene.json"}};

    REQUIRE(answer.sdlSuggested() != nullptr);
    CHECK(std::string{answer.sdlSuggested()} == "C:/scenes/\xC5\x81\xC3\xB3"
                                                "d\xC5\xBA.scene.json");
}

TEST_CASE("A file dialog with nowhere suggested starts where the operating system chooses",
          "[platform][file_dialog]") {
    const real::platform::detail::FileDialogAnswer answer{kModelFilters, {}};

    CHECK(answer.sdlSuggested() == nullptr);
}
