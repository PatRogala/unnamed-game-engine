#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"
#include "real/tool_ui/context.hpp"
#include "real/tool_ui/error.hpp"

#include <SDL3/SDL.h>
#include <catch2/catch_test_macros.hpp>

#include <span>
#include <utility>

#include <imgui.h>

// Like the platform tests, these run on SDL's offscreen video driver, which needs no display or
// GPU, so they also run on CI machines.

namespace {

real::platform::Platform createOffscreenPlatform() {
    REQUIRE(SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen"));
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    return std::move(*platform);
}

// The one window SDL has open. ImGui's SDL backend ignores events meant for other windows.
SDL_WindowID onlyWindowId() {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    REQUIRE(windows != nullptr);
    REQUIRE(count == 1);
    const SDL_WindowID id = SDL_GetWindowID(std::span(windows, 1).front());
    SDL_free(static_cast<void*>(windows));
    return id;
}

} // namespace

TEST_CASE("toString describes every tool UI error", "[tool_ui]") {
    CHECK(real::tool_ui::toString(real::tool_ui::Error::InitFailed) == "init failed");
}

TEST_CASE("Mouse movement the platform collects reaches the tool UI", "[tool_ui]") {
    auto platform = createOffscreenPlatform();
    const auto window = platform.createWindow({.title = "test", .windowSize = {320, 240}});
    REQUIRE(window.has_value());
    auto ui = real::tool_ui::Context::create(platform, *window);
    REQUIRE(ui.has_value());
    // Stands in for the renderer's backend, which this test does not create: without one, ImGui
    // expects its font atlas to have been built the old way before the first frame.
    ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures;

    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.windowID = onlyWindowId();
    event.motion.x = 40.0F;
    event.motion.y = 30.0F;
    REQUIRE(SDL_PushEvent(&event));
    (void)platform.pollEvents();
    ui->beginFrame();

    CHECK(ImGui::GetIO().MousePos.x == 40.0F);
    CHECK(ImGui::GetIO().MousePos.y == 30.0F);
    // The platform's own input state is still updated: the tool UI only listens in.
    CHECK(platform.input().mousePosition().x == 40.0F);

    (void)ui->endFrame();
}

TEST_CASE("A tool UI context can be created again after the previous one is destroyed",
          "[tool_ui]") {
    auto platform = createOffscreenPlatform();
    const auto window = platform.createWindow({.title = "test"});
    REQUIRE(window.has_value());

    {
        const auto first = real::tool_ui::Context::create(platform, *window);
        REQUIRE(first.has_value());
    }
    CHECK(ImGui::GetCurrentContext() == nullptr);

    // A second context would fail an assertion if the first had left its event observer or its
    // ImGui context behind.
    const auto second = real::tool_ui::Context::create(platform, *window);
    CHECK(second.has_value());
}
