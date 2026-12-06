#include "real/tool_ui/context.hpp"

#include "real/assert.hpp"
#include "real/log.hpp"
#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>

#include <memory>
#include <utility>

#include "../platform/sdl_access.hpp"
#include <imgui.h>
#include <imgui_impl_sdl3.h>

namespace real::tool_ui {

namespace detail {

struct ContextState {
    ContextState() = default;
    ContextState(const ContextState&) = delete;
    ContextState& operator=(const ContextState&) = delete;
    ContextState(ContextState&&) = delete;
    ContextState& operator=(ContextState&&) = delete;
    ~ContextState();

    platform::Platform* platform = nullptr;
    SDL_Window* window = nullptr;
    ImGuiContext* imgui = nullptr;
    bool sdlBackend = false;
    // The display scale the style was last sized for.
    float displayScale = 0.0F;
    bool inFrame = false;
};

// In the reverse order of create().
ContextState::~ContextState() {
    if (platform != nullptr) {
        platform::detail::SdlAccess::clearEventObserver(*platform);
    }
    if (sdlBackend) {
        ImGui_ImplSDL3_Shutdown();
    }
    if (imgui != nullptr) {
        ImGui::DestroyContext(imgui);
    }
}

} // namespace detail

namespace {

// SDL reports 0 when it cannot tell; the UI is then drawn at its authored size.
float displayScaleOf(SDL_Window* window) {
    const float scale = SDL_GetWindowDisplayScale(window);
    return scale > 0.0F ? scale : 1.0F;
}

// Sizes the style for the display scale. ScaleAllSizes() multiplies the sizes it is given, so the
// style starts again from the defaults rather than scaling an already scaled one. The fonts are
// rasterised at their scaled size, which keeps them sharp.
void applyDisplayScale(detail::ContextState& state, float scale) {
    ImGuiStyle style;
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    ImGui::GetStyle() = style;
    state.displayScale = scale;
    REAL_LOG_DEBUG(ToolUi, "sized for a display scale of {}", scale);
}

} // namespace

std::expected<Context, Error> Context::create(platform::Platform& platform,
                                              const platform::Window& window) {
    // ImGui's backends keep their state in the current ImGui context, so a second context would
    // have no backends of its own.
    REAL_ASSERT(ImGui::GetCurrentContext() == nullptr,
                "only one tool UI context can exist at a time");
    IMGUI_CHECKVERSION();

    auto state = std::make_unique<detail::ContextState>();
    state->window = platform::detail::SdlAccess::window(window);
    state->imgui = ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    // Layouts are not saved yet, so no imgui.ini is written to the working directory.
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

    if (!ImGui_ImplSDL3_InitForD3D(state->window)) {
        REAL_LOG_ERROR(ToolUi, "ImGui's SDL backend could not be started: {}", SDL_GetError());
        return std::unexpected(Error::InitFailed);
    }
    state->sdlBackend = true;
    applyDisplayScale(*state, displayScaleOf(state->window));

    platform::detail::SdlAccess::setEventObserver(
        platform, [](const SDL_Event& event) { ImGui_ImplSDL3_ProcessEvent(&event); });
    state->platform = &platform;

    REAL_LOG_INFO(ToolUi, "Dear ImGui {}", ImGui::GetVersion());
    return Context{std::move(state)};
}

Context::Context(std::unique_ptr<detail::ContextState> state) noexcept
    : m_state(std::move(state)) {}

Context::Context(Context&& other) noexcept = default;
Context::~Context() = default;

void Context::beginFrame() {
    REAL_ASSERT(m_state != nullptr, "beginFrame on a moved-from tool UI context");
    REAL_ASSERT(!m_state->inFrame, "beginFrame twice without endFrame");

    // Checked every frame rather than on SDL's display-scale event, so that a change is picked up
    // however it happens, such as the window moving to another display.
    if (const float scale = displayScaleOf(m_state->window); scale != m_state->displayScale) {
        applyDisplayScale(*m_state, scale);
    }
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    m_state->inFrame = true;
}

ImDrawData* Context::endFrame() {
    REAL_ASSERT(m_state != nullptr, "endFrame on a moved-from tool UI context");
    REAL_ASSERT(m_state->inFrame, "endFrame without beginFrame");
    ImGui::Render();
    m_state->inFrame = false;
    return ImGui::GetDrawData();
}

} // namespace real::tool_ui
