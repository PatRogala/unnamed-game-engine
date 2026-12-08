#ifndef REAL_SRC_PLATFORM_FILE_DIALOG_HPP
#define REAL_SRC_PLATFORM_FILE_DIALOG_HPP

#include "real/platform/platform.hpp"

#include <SDL3/SDL_dialog.h>

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace real::platform::detail {

// What a file dialog shares between the main thread and the thread SDL answers it on, which
// may be another one. Kept alive by both: the platform forgets the dialog when its window or the
// platform itself is destroyed, which may happen before SDL answers.
class FileDialogAnswer {
  public:
    struct Answer {
        // Nothing if the user cancelled or the dialog failed.
        std::optional<std::filesystem::path> path;
    };

    // suggested is where the dialog starts, or empty for wherever the operating system chooses.
    FileDialogAnswer(std::span<const FileFilter> filters, const std::filesystem::path& suggested);

    FileDialogAnswer(const FileDialogAnswer&) = delete;
    FileDialogAnswer& operator=(const FileDialogAnswer&) = delete;
    FileDialogAnswer(FileDialogAnswer&&) = delete;
    FileDialogAnswer& operator=(FileDialogAnswer&&) = delete;
    ~FileDialogAnswer() = default;

    // The filters in SDL's terms. SDL needs them until it answers, so they point into this object.
    [[nodiscard]] std::span<const SDL_DialogFileFilter> sdlFilters() const noexcept {
        return m_sdlFilters;
    }

    // Where the dialog starts, in UTF-8 as SDL takes it, or null if nowhere was suggested. Kept
    // here, like the filters, because SDL does not say how long it needs it.
    [[nodiscard]] const char* sdlSuggested() const noexcept {
        return m_suggested.empty() ? nullptr : m_suggested.c_str();
    }

    // Called once, from any thread, when SDL answers.
    void give(Answer answer);

    // The answer, taken from this object, if it has been given; otherwise nothing.
    [[nodiscard]] std::optional<Answer> take();

  private:
    std::vector<FileFilter> m_filters;
    std::vector<SDL_DialogFileFilter> m_sdlFilters;
    std::string m_suggested;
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
