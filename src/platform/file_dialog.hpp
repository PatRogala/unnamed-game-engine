#ifndef REAL_SRC_PLATFORM_FILE_DIALOG_HPP
#define REAL_SRC_PLATFORM_FILE_DIALOG_HPP

#include "real/platform/platform.hpp"

#include <SDL3/SDL_dialog.h>

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace real::platform::detail {

// What an open-file dialog shares between the main thread and the thread SDL answers it on, which
// may be another one. Kept alive by both: the platform forgets the dialog when its window or the
// platform itself is destroyed, which may happen before SDL answers.
class FileDialogAnswer {
  public:
    struct Answer {
        // Nothing if the user cancelled or the dialog failed.
        std::optional<std::filesystem::path> path;
    };

    explicit FileDialogAnswer(std::span<const FileFilter> filters);

    FileDialogAnswer(const FileDialogAnswer&) = delete;
    FileDialogAnswer& operator=(const FileDialogAnswer&) = delete;
    FileDialogAnswer(FileDialogAnswer&&) = delete;
    FileDialogAnswer& operator=(FileDialogAnswer&&) = delete;
    ~FileDialogAnswer() = default;

    // The filters in SDL's terms. SDL needs them until it answers, so they point into this object.
    [[nodiscard]] std::span<const SDL_DialogFileFilter> sdlFilters() const noexcept {
        return m_sdlFilters;
    }

    // Called once, from any thread, when SDL answers.
    void give(Answer answer);

    // The answer, taken from this object, if it has been given; otherwise nothing.
    [[nodiscard]] std::optional<Answer> take();

  private:
    std::vector<FileFilter> m_filters;
    std::vector<SDL_DialogFileFilter> m_sdlFilters;
    std::mutex m_mutex;
    std::optional<Answer> m_answer;
};

// SDL's callbacks take a plain pointer, so a copy of the shared pointer is made on the heap for
// answerFileDialog(), which deletes it.
[[nodiscard]] void* toUserdata(std::shared_ptr<FileDialogAnswer> answer);

// The callback SDL calls, exactly once, with a dialog's answer. userdata comes from toUserdata().
void SDLCALL answerFileDialog(void* userdata, const char* const* files, int filter);

} // namespace real::platform::detail

#endif // REAL_SRC_PLATFORM_FILE_DIALOG_HPP
