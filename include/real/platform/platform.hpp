#ifndef REAL_PLATFORM_PLATFORM_HPP
#define REAL_PLATFORM_PLATFORM_HPP

#include "real/platform/error.hpp"
#include "real/platform/event.hpp"
#include "real/platform/input_state.hpp"
#include "real/platform/window.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Declared, not included, for the same reason as SDL_Window in window.hpp.
union SDL_Event;

namespace real::platform {

namespace detail {
// What a file dialog shares with the thread the operating system answers it on. Defined in
// src/platform/file_dialog.hpp; not part of the public API.
class FileDialogAnswer;
} // namespace detail

// One kind of file a file dialog offers, such as
// {.name = "glTF models", .extensions = "gltf;glb"}: a name the user sees, and the file extensions
// it allows, without dots and separated by semicolons.
struct FileFilter {
    std::string name;
    std::string extensions;
};

// Called with the path of the file the user chose in a file dialog, or with nothing.
using FileChosen = std::function<void(std::optional<std::filesystem::path>)>;

// The engine's connection to the operating system's windowing and input (see CONTEXT.md).
// Only one can exist at a time. Create it before any window and destroy it after every window:
//
//   auto platform = real::platform::Platform::create();
//   auto window = platform->createWindow({.title = "Demo"});
//   while (running) {
//       for (const Event& event : platform->pollEvents()) { ... }
//       if (platform->input().wasPressed(Key::Escape)) { ... }
//   }
class Platform {
  public:
    //   InitFailed  the operating system's windowing could not be started
    [[nodiscard]] static std::expected<Platform, Error> create();

    Platform(Platform&& other) noexcept;
    Platform& operator=(Platform&&) = delete;
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;
    ~Platform();

    // Only one window can exist at a time.
    //
    //   WindowCreationFailed  the operating system refused to create the window
    [[nodiscard]] std::expected<Window, Error> createWindow(const WindowDesc& desc);

    // Starts a new frame: collects everything the operating system reported since the previous
    // call, updates the input state, and returns the events in the order they happened.
    [[nodiscard]] std::vector<Event> pollEvents();

    [[nodiscard]] const InputState& input() const noexcept {
        return m_input;
    }

    // Begins mouse capture (see CONTEXT.md) for the window, which must exist. While it lasts,
    // input().mousePosition() stays where the cursor was when it began, and input().mouseDelta()
    // keeps reporting motion in the same window size units as without capture, even at the
    // window's edges. It lasts until endMouseCapture(), or until the window loses focus, after
    // which pollEvents() has ended it; input().isMouseCaptured() tells which. Beginning it again
    // while it lasts changes nothing.
    //
    //   MouseCaptureFailed  the operating system refused to capture the mouse
    [[nodiscard]] std::expected<void, Error> beginMouseCapture();

    // Ends mouse capture and puts the cursor back where it was when capture began. Does nothing
    // if the mouse is not captured.
    void endMouseCapture();

    // Shows the operating system's dialog for choosing one file to open, over window, offering the
    // files filters allow, and returns at once; the application keeps running while it is open.
    // Only one file dialog, open or save, can be open at a time. Once the user chooses a file or
    // cancels, a later pollEvents() calls onChosen, on its own thread, with the file's path, or
    // with nothing if the user cancelled or the dialog failed, which is logged. onChosen is never
    // called once window has been destroyed, nor once the platform has.
    void showOpenFileDialog(const Window& window, std::span<const FileFilter> filters,
                            FileChosen onChosen);

    // Shows the operating system's dialog for choosing where to save one file, over window, as
    // showOpenFileDialog() does. The chosen file may already exist; the operating system asks the
    // user before choosing one that does. suggested, unless empty, is the folder, or the file, the
    // dialog starts at; not every operating system honours it.
    void showSaveFileDialog(const Window& window, std::span<const FileFilter> filters,
                            const std::filesystem::path& suggested, FileChosen onChosen);

    // Whether a file dialog, open or save, is waiting for its answer to be delivered.
    [[nodiscard]] bool isFileDialogOpen() const noexcept {
        return m_fileDialog.has_value();
    }

  private:
    friend struct detail::SdlAccess;

    struct PendingFileDialog {
        std::shared_ptr<detail::FileDialogAnswer> answer;
        // SDL's ID for the window the dialog belongs to. SDL never reuses one, so it tells whether
        // that window still exists.
        std::uint32_t windowId = 0;
        FileChosen onChosen;
    };

    Platform() noexcept;

    // Begins waiting for a file dialog over window, as showOpenFileDialog() and
    // showSaveFileDialog() do, without showing it. Returns where its answer is to be given.
    [[nodiscard]] std::shared_ptr<detail::FileDialogAnswer>
    awaitFileDialog(const Window& window, std::span<const FileFilter> filters,
                    const std::filesystem::path& suggested, FileChosen onChosen);

    // Calls the file dialog's onChosen if its answer has arrived, or forgets the dialog if
    // its window is gone.
    void deliverFileDialogAnswer();

    InputState m_input;
    // Sees every event pollEvents() collects; set through detail::SdlAccess.
    std::function<void(const SDL_Event&)> m_eventObserver;
    std::optional<PendingFileDialog> m_fileDialog;
    bool m_ownsSdl = false;
};

// The folder the running executable is in, absolute, such as where an application finds the files
// its build copied next to it. Unlike the working directory, it does not depend on where the
// application was started from. Needs no Platform.
//
//   ExecutableDirectoryUnknown  the operating system did not say where the executable is
[[nodiscard]] std::expected<std::filesystem::path, Error> executableDirectory();

} // namespace real::platform

#endif // REAL_PLATFORM_PLATFORM_HPP
