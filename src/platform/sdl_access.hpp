#ifndef REAL_SRC_PLATFORM_SDL_ACCESS_HPP
#define REAL_SRC_PLATFORM_SDL_ACCESS_HPP

#include "real/assert.hpp"
#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>

#include <functional>
#include <span>
#include <utility>

#include "file_dialog.hpp"

namespace real::platform::detail {

// What the engine's own subsystems that talk to SDL, such as tool_ui, need from the platform.
// It lives under src/ so that applications never see SDL; see
// docs/adr/0015-dear-imgui-for-the-tool-ui.md.
struct SdlAccess {
    [[nodiscard]] static SDL_Window* window(const Window& window) noexcept {
        return window.m_window.get();
    }

    // Has pollEvents() hand each event it collects to the observer, in order, before updating
    // the input state. Only one observer can be set at a time; clear it before the platform is
    // destroyed.
    static void setEventObserver(Platform& platform,
                                 std::function<void(const SDL_Event&)> observer) {
        REAL_ASSERT(!platform.m_eventObserver, "only one event observer can be set at a time");
        REAL_ASSERT(observer != nullptr, "set an event observer, or clear it instead");
        platform.m_eventObserver = std::move(observer);
    }

    static void clearEventObserver(Platform& platform) noexcept {
        platform.m_eventObserver = nullptr;
    }

    // Begins waiting for a file dialog as Platform::showOpenFileDialog() and showSaveFileDialog()
    // do, without showing one, for tests that stand in for the operating system's answer. Returns
    // the userdata to call detail::answerFileDialog() with, exactly once.
    [[nodiscard]] static void* awaitFileDialog(Platform& platform, const Window& window,
                                               std::span<const FileFilter> filters,
                                               FileChosen onChosen) {
        return toUserdata(platform.awaitFileDialog(window, filters, {}, std::move(onChosen)));
    }
};

} // namespace real::platform::detail

#endif // REAL_SRC_PLATFORM_SDL_ACCESS_HPP
