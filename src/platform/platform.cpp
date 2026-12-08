#include "real/platform/platform.hpp"

#include "real/assert.hpp"
#include "real/io/utf8_path.hpp"
#include "real/log.hpp"
#include "real/platform/key.hpp"

#include <SDL3/SDL.h>
#include <glm/vec2.hpp>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "file_dialog.hpp"

namespace real::platform {
namespace {

// Key's values are USB HID usage IDs, and so are SDL's scancodes, which makes translating one
// into the other a cast. These checks make sure every named key agrees.
static_assert(std::to_underlying(Key::A) == SDL_SCANCODE_A);
static_assert(std::to_underlying(Key::Z) == SDL_SCANCODE_Z);
static_assert(std::to_underlying(Key::Digit1) == SDL_SCANCODE_1);
static_assert(std::to_underlying(Key::Digit9) == SDL_SCANCODE_9);
static_assert(std::to_underlying(Key::Digit0) == SDL_SCANCODE_0);
static_assert(std::to_underlying(Key::Enter) == SDL_SCANCODE_RETURN);
static_assert(std::to_underlying(Key::Escape) == SDL_SCANCODE_ESCAPE);
static_assert(std::to_underlying(Key::Backspace) == SDL_SCANCODE_BACKSPACE);
static_assert(std::to_underlying(Key::Tab) == SDL_SCANCODE_TAB);
static_assert(std::to_underlying(Key::Space) == SDL_SCANCODE_SPACE);
static_assert(std::to_underlying(Key::F1) == SDL_SCANCODE_F1);
static_assert(std::to_underlying(Key::F12) == SDL_SCANCODE_F12);
static_assert(std::to_underlying(Key::Delete) == SDL_SCANCODE_DELETE);
static_assert(std::to_underlying(Key::Right) == SDL_SCANCODE_RIGHT);
static_assert(std::to_underlying(Key::Left) == SDL_SCANCODE_LEFT);
static_assert(std::to_underlying(Key::Down) == SDL_SCANCODE_DOWN);
static_assert(std::to_underlying(Key::Up) == SDL_SCANCODE_UP);
static_assert(std::to_underlying(Key::LeftCtrl) == SDL_SCANCODE_LCTRL);
static_assert(std::to_underlying(Key::LeftShift) == SDL_SCANCODE_LSHIFT);
static_assert(std::to_underlying(Key::LeftAlt) == SDL_SCANCODE_LALT);
static_assert(std::to_underlying(Key::RightCtrl) == SDL_SCANCODE_RCTRL);
static_assert(std::to_underlying(Key::RightShift) == SDL_SCANCODE_RSHIFT);
static_assert(std::to_underlying(Key::RightAlt) == SDL_SCANCODE_RALT);
// The letters, digits, and function keys are contiguous in both, so checking each range's ends
// covers the keys between them.
static_assert(SDL_SCANCODE_Z - SDL_SCANCODE_A == 25);
static_assert(SDL_SCANCODE_0 - SDL_SCANCODE_1 == 9);
static_assert(SDL_SCANCODE_F12 - SDL_SCANCODE_F1 == 11);
static_assert(kKeyCount == static_cast<std::size_t>(SDL_SCANCODE_COUNT));

static_assert(std::to_underlying(MouseButton::Left) == SDL_BUTTON_LEFT);
static_assert(std::to_underlying(MouseButton::Middle) == SDL_BUTTON_MIDDLE);
static_assert(std::to_underlying(MouseButton::Right) == SDL_BUTTON_RIGHT);
static_assert(std::to_underlying(MouseButton::X1) == SDL_BUTTON_X1);
static_assert(std::to_underlying(MouseButton::X2) == SDL_BUTTON_X2);
static_assert(kMouseButtonCount == static_cast<std::size_t>(SDL_BUTTON_X2) + 1);

// The one window there can be, or null if there is none.
SDL_Window* currentWindow() {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    SDL_Window* window = (windows != nullptr && count > 0) ? *windows : nullptr;
    SDL_free(static_cast<void*>(windows));
    return window;
}

// Used only by assertions, so it is unused when they are off.
[[maybe_unused]] std::size_t openWindowCount() {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    SDL_free(static_cast<void*>(windows));
    return static_cast<std::size_t>(count);
}

void applyKeyboardEvent(InputState& input, const SDL_KeyboardEvent& event) {
    // SDL reports scancodes it cannot place as SDL_SCANCODE_UNKNOWN (0), which is below
    // kKeyCount and is never queried.
    const int scancode = event.scancode;
    if (event.repeat || scancode < 0 || std::cmp_greater_equal(scancode, kKeyCount)) {
        return;
    }
    const auto key = static_cast<Key>(event.scancode);
    if (event.down) {
        input.keyDown(key);
    } else {
        input.keyUp(key);
    }
}

void applyMouseButtonEvent(InputState& input, const SDL_MouseButtonEvent& event) {
    if (event.button == 0 || event.button >= kMouseButtonCount) {
        return;
    }
    const auto button = static_cast<MouseButton>(event.button);
    if (event.down) {
        input.mouseButtonDown(button);
    } else {
        input.mouseButtonUp(button);
    }
}

void applyWheelEvent(InputState& input, const SDL_MouseWheelEvent& event) {
    // With "natural scrolling" turned on, the operating system reports the wheel reversed;
    // undo that so positive always means away from the user.
    const float sign = event.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
    input.wheelMoved(event.y * sign);
}

} // namespace

Platform::Platform() noexcept : m_ownsSdl(true) {}

Platform::Platform(Platform&& other) noexcept
    : m_input(other.m_input), m_eventObserver(std::exchange(other.m_eventObserver, nullptr)),
      m_fileDialog(std::exchange(other.m_fileDialog, std::nullopt)),
      m_ownsSdl(std::exchange(other.m_ownsSdl, false)) {}

Platform::~Platform() {
    if (!m_ownsSdl) {
        return;
    }
    REAL_ASSERT(openWindowCount() == 0, "destroy every window before the platform");
    REAL_ASSERT(!m_eventObserver, "destroy the tool UI context before the platform");
    SDL_Quit();
}

std::expected<Platform, Error> Platform::create() {
    REAL_ASSERT(SDL_WasInit(SDL_INIT_VIDEO) == 0, "only one platform can exist at a time");

    // During mouse capture SDL reports the mouse's raw motion, which ignores the pointer speed and
    // acceleration the user chose. Applying them keeps mouseDelta() in window size units, so
    // whatever the mouse steers moves as fast with capture as without it.
    if (!SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "1")) {
        REAL_LOG_WARN(Platform, "could not scale captured mouse motion: {}", SDL_GetError());
    }

    // SDL's own main() is not used: on Windows SDL only offers it, and SDL_Init works without
    // it, so the engine does not include SDL_main.h.
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        REAL_LOG_ERROR(Platform, "SDL_Init failed: {}", SDL_GetError());
        return std::unexpected(Error::InitFailed);
    }
    REAL_LOG_INFO(Platform, "SDL {}.{}.{}, video driver {}", SDL_MAJOR_VERSION, SDL_MINOR_VERSION,
                  SDL_MICRO_VERSION, SDL_GetCurrentVideoDriver());
    return Platform{};
}

// Not const: creating a window changes SDL's process-wide state, which this object owns, even
// though none of its members change.
// NOLINTNEXTLINE(readability-make-member-function-const)
std::expected<Window, Error> Platform::createWindow(const WindowDesc& desc) {
    REAL_ASSERT(m_ownsSdl, "createWindow on a moved-from platform");
    REAL_ASSERT(openWindowCount() == 0, "only one window can exist at a time");

    // High pixel density gives the window its true pixel count on scaled displays, rather than
    // a smaller image the operating system stretches.
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (desc.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (desc.maximized) {
        flags |= SDL_WINDOW_MAXIMIZED;
    }
    if (desc.hidden) {
        flags |= SDL_WINDOW_HIDDEN;
    }
    SDL_Window* window =
        SDL_CreateWindow(desc.title.c_str(), desc.windowSize.x, desc.windowSize.y, flags);
    if (window == nullptr) {
        REAL_LOG_ERROR(Platform, "SDL_CreateWindow failed: {}", SDL_GetError());
        return std::unexpected(Error::WindowCreationFailed);
    }
    return Window{window};
}

std::vector<Event> Platform::pollEvents() {
    REAL_ASSERT(m_ownsSdl, "pollEvents on a moved-from platform");
    m_input.beginFrame();

    std::vector<Event> events;
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        if (m_eventObserver) {
            m_eventObserver(event);
        }
        switch (event.type) {
        case SDL_EVENT_QUIT:
            // Closing the only window also arrives as SDL_EVENT_QUIT, so window close requests
            // need no handling of their own while there is one window.
            events.emplace_back(QuitRequested{});
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            events.emplace_back(WindowResized{{event.window.data1, event.window.data2}});
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_WINDOW_DESTROYED:
            // SDL only pauses capture while the window has no focus and resumes it when focus
            // returns. Ending it instead means the application never finds the mouse captured
            // again without having asked.
            endMouseCapture();
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            applyKeyboardEvent(m_input, event.key);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            applyMouseButtonEvent(m_input, event.button);
            break;
        case SDL_EVENT_MOUSE_MOTION:
            m_input.mouseMoved({event.motion.x, event.motion.y},
                               {event.motion.xrel, event.motion.yrel});
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            applyWheelEvent(m_input, event.wheel);
            break;
        default:
            break;
        }
    }
    deliverFileDialogAnswer();
    return events;
}

std::expected<void, Error> Platform::beginMouseCapture() {
    REAL_ASSERT(m_ownsSdl, "beginMouseCapture on a moved-from platform");
    if (m_input.isMouseCaptured()) {
        return {};
    }
    SDL_Window* window = currentWindow();
    REAL_ASSERT(window != nullptr, "mouse capture needs a window");
    // SDL calls this relative mouse mode: it hides the cursor, keeps it inside the window, and
    // reports motion even when the cursor cannot move any further.
    if (!SDL_SetWindowRelativeMouseMode(window, true)) {
        REAL_LOG_ERROR(Platform, "SDL_SetWindowRelativeMouseMode failed: {}", SDL_GetError());
        return std::unexpected(Error::MouseCaptureFailed);
    }
    m_input.mouseCaptureChanged(true);
    return {};
}

void Platform::endMouseCapture() {
    REAL_ASSERT(m_ownsSdl, "endMouseCapture on a moved-from platform");
    if (!m_input.isMouseCaptured()) {
        return;
    }
    m_input.mouseCaptureChanged(false);
    SDL_Window* window = currentWindow();
    if (window == nullptr) {
        // The window was destroyed, and its capture with it.
        return;
    }
    // Ending relative mode puts the cursor where SDL's own record of the mouse position says,
    // which drifts with the motion during capture. Warping first, as SDL's documentation
    // advises, moves that record back to where capture began. The input state's position stayed
    // there all along.
    const glm::vec2 position = m_input.mousePosition();
    SDL_WarpMouseInWindow(window, position.x, position.y);
    if (!SDL_SetWindowRelativeMouseMode(window, false)) {
        REAL_LOG_ERROR(Platform, "SDL_SetWindowRelativeMouseMode failed: {}", SDL_GetError());
    }
}

void Platform::showOpenFileDialog(const Window& window, std::span<const FileFilter> filters,
                                  FileChosen onChosen) {
    std::shared_ptr<detail::FileDialogAnswer> answer =
        awaitFileDialog(window, filters, {}, std::move(onChosen));
    // They stay valid as long as the answer, which the userdata keeps alive until SDL answers.
    const std::span<const SDL_DialogFileFilter> sdlFilters = answer->sdlFilters();
    // SDL may call answerFileDialog() before this returns, or later from another thread.
    SDL_ShowOpenFileDialog(&detail::answerFileDialog, detail::toUserdata(std::move(answer)),
                           window.m_window.get(), sdlFilters.data(),
                           static_cast<int>(sdlFilters.size()), nullptr, false);
}

void Platform::showSaveFileDialog(const Window& window, std::span<const FileFilter> filters,
                                  const std::filesystem::path& suggested, FileChosen onChosen) {
    std::shared_ptr<detail::FileDialogAnswer> answer =
        awaitFileDialog(window, filters, suggested, std::move(onChosen));
    // As in showOpenFileDialog(), these stay valid until SDL answers.
    const std::span<const SDL_DialogFileFilter> sdlFilters = answer->sdlFilters();
    const char* const sdlSuggested = answer->sdlSuggested();
    SDL_ShowSaveFileDialog(&detail::answerFileDialog, detail::toUserdata(std::move(answer)),
                           window.m_window.get(), sdlFilters.data(),
                           static_cast<int>(sdlFilters.size()), sdlSuggested);
}

std::shared_ptr<detail::FileDialogAnswer>
Platform::awaitFileDialog(const Window& window, std::span<const FileFilter> filters,
                          const std::filesystem::path& suggested, FileChosen onChosen) {
    REAL_ASSERT(m_ownsSdl, "a file dialog on a moved-from platform");
    REAL_ASSERT(window.m_window != nullptr, "a file dialog over a moved-from window");
    REAL_ASSERT(!m_fileDialog, "only one file dialog can be open at a time");
    REAL_ASSERT(onChosen != nullptr, "a file dialog needs somewhere to send its answer");
    const SDL_WindowID windowId = SDL_GetWindowID(window.m_window.get());
    REAL_ASSERT(windowId != 0, "SDL_GetWindowID only fails for an invalid window");
    auto answer = std::make_shared<detail::FileDialogAnswer>(filters, suggested);
    m_fileDialog =
        PendingFileDialog{.answer = answer, .windowId = windowId, .onChosen = std::move(onChosen)};
    return answer;
}

void Platform::deliverFileDialogAnswer() {
    if (!m_fileDialog) {
        return;
    }
    if (SDL_GetWindowFromID(m_fileDialog->windowId) == nullptr) {
        // The window it belongs to is gone, and whatever the user chooses was meant for it.
        m_fileDialog.reset();
        return;
    }
    std::optional<detail::FileDialogAnswer::Answer> answer = m_fileDialog->answer->take();
    if (!answer) {
        return;
    }
    // Forgotten before onChosen runs, so that onChosen can open another dialog.
    FileChosen onChosen = std::move(m_fileDialog->onChosen);
    m_fileDialog.reset();
    onChosen(std::move(answer->path));
}

std::expected<std::filesystem::path, Error> executableDirectory() {
    const char* const basePath = SDL_GetBasePath();
    if (basePath == nullptr) {
        REAL_LOG_ERROR(Platform, "SDL_GetBasePath failed: {}", SDL_GetError());
        return std::unexpected(Error::ExecutableDirectoryUnknown);
    }
    // SDL's paths are UTF-8.
    return io::pathFromUtf8(basePath);
}

} // namespace real::platform
