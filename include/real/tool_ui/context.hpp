#ifndef REAL_TOOL_UI_CONTEXT_HPP
#define REAL_TOOL_UI_CONTEXT_HPP

#include "real/tool_ui/error.hpp"

#include <expected>
#include <memory>

// Declared, not included: the application includes <imgui.h> itself to build the tool UI.
struct ImDrawData;

namespace real::platform {
class Platform;
class Window;
} // namespace real::platform

namespace real::tool_ui {

namespace detail {
// Defined in context.cpp, so that this header needs neither SDL's headers nor ImGui's.
struct ContextState;
} // namespace detail

// The tool UI's Dear ImGui context, fed with the window's input (see "tool UI" in CONTEXT.md).
// The application builds the tool UI with ImGui's own functions between beginFrame() and
// endFrame(), and hands the result to the renderer:
//
//   auto ui = real::tool_ui::Context::create(*platform, *window);
//   auto renderer = real::render::Renderer::create(*window, {.toolUi = true});
//   while (running) {
//       platform->pollEvents();
//       ui->beginFrame();
//       ImGui::ShowDemoWindow();
//       renderer->renderFrame({.ui = ui->endFrame()});
//   }
//
// Only one can exist at a time. It borrows the platform and the window: create it after both and
// destroy it before either, and move neither while it exists. A renderer that draws the tool UI
// must be created after it and destroyed before it. See
// docs/adr/0015-dear-imgui-for-the-tool-ui.md.
class Context {
  public:
    //   InitFailed  ImGui's SDL backend could not be started for the window
    [[nodiscard]] static std::expected<Context, Error> create(platform::Platform& platform,
                                                              const platform::Window& window);

    Context(Context&& other) noexcept;
    Context& operator=(Context&&) = delete;
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    ~Context();

    // Starts describing the tool UI for this frame. Call it after the platform's pollEvents(), so
    // that the tool UI sees this frame's input.
    void beginFrame();

    // Finishes the frame begun by beginFrame() and returns what to draw, for FrameDesc::ui. It
    // stays valid until the next beginFrame().
    [[nodiscard]] ImDrawData* endFrame();

  private:
    explicit Context(std::unique_ptr<detail::ContextState> state) noexcept;

    std::unique_ptr<detail::ContextState> m_state;
};

} // namespace real::tool_ui

#endif // REAL_TOOL_UI_CONTEXT_HPP
