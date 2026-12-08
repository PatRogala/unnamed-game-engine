#include "file_dialog.hpp"

#include "real/assert.hpp"
#include "real/io/utf8_path.hpp"
#include "real/log.hpp"

#include <SDL3/SDL_error.h>

#include <memory>
#include <utility>

namespace real::platform::detail {

FileDialogAnswer::FileDialogAnswer(std::span<const FileFilter> filters,
                                   const std::filesystem::path& suggested)
    : m_filters(filters.begin(), filters.end()), m_suggested(io::toUtf8(suggested)) {
    // Built after m_filters stops changing, so that the pointers into its strings stay valid.
    m_sdlFilters.reserve(m_filters.size());
    for (const FileFilter& filter : m_filters) {
        m_sdlFilters.push_back({.name = filter.name.c_str(), .pattern = filter.extensions.c_str()});
    }
}

void FileDialogAnswer::give(Answer answer) {
    const std::scoped_lock lock{m_mutex};
    REAL_ASSERT(!m_answer, "a file dialog is answered once");
    m_answer = std::move(answer);
}

std::optional<FileDialogAnswer::Answer> FileDialogAnswer::take() {
    const std::scoped_lock lock{m_mutex};
    return std::exchange(m_answer, std::nullopt);
}

void* toUserdata(std::shared_ptr<FileDialogAnswer> answer) {
    return std::make_unique<std::shared_ptr<FileDialogAnswer>>(std::move(answer)).release();
}

void SDLCALL answerFileDialog(void* userdata, const char* const* files, int /*filter*/) {
    const std::unique_ptr<std::shared_ptr<FileDialogAnswer>> answer{
        static_cast<std::shared_ptr<FileDialogAnswer>*>(userdata)};
    if (files == nullptr) {
        REAL_LOG_ERROR(Platform, "the file dialog failed: {}", SDL_GetError());
        (*answer)->give({});
        return;
    }
    // An empty list means the user cancelled.
    (*answer)->give(
        {.path = *files == nullptr ? std::nullopt : std::optional{io::pathFromUtf8(*files)}});
}

} // namespace real::platform::detail
