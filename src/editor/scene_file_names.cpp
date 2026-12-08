#include "real/editor/scene_file_names.hpp"

#include "real/io/utf8_path.hpp"

#include <algorithm>
#include <format>
#include <string>

namespace real::editor {

namespace {

constexpr std::string_view kTitleSuffix = " - real-engine editor";

char asciiLower(char character) {
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a')
                                                : character;
}

// Whether name ends in suffix, which is lowercase ASCII, in any case.
bool endsWithIgnoringCase(std::string_view name, std::string_view suffix) {
    if (name.size() < suffix.size()) {
        return false;
    }
    return std::ranges::equal(name.substr(name.size() - suffix.size()), suffix, {}, asciiLower);
}

} // namespace

bool isSceneFile(const std::filesystem::path& path) {
    return endsWithIgnoringCase(io::toUtf8(path.filename()), kSceneFileExtension);
}

std::filesystem::path withSceneFileExtension(std::filesystem::path path) {
    const std::string name = io::toUtf8(path.filename());
    if (endsWithIgnoringCase(name, kSceneFileExtension)) {
        return path;
    }
    constexpr std::string_view kScene = ".scene";
    constexpr std::string_view kJson = ".json";
    std::string completed;
    if (endsWithIgnoringCase(name, kScene)) {
        completed = std::format("{}{}", name, kJson);
    } else if (endsWithIgnoringCase(name, kJson)) {
        completed =
            std::format("{}{}", name.substr(0, name.size() - kJson.size()), kSceneFileExtension);
    } else {
        completed = std::format("{}{}", name, kSceneFileExtension);
    }
    path.replace_filename(io::pathFromUtf8(completed));
    return path;
}

std::string sceneName(const std::optional<std::filesystem::path>& sceneFile) {
    return sceneFile ? io::toUtf8(sceneFile->filename()) : "Untitled";
}

std::string editorWindowTitle(const std::optional<std::filesystem::path>& sceneFile,
                              bool unsavedChanges) {
    return std::format("{}{}{}", sceneName(sceneFile), kTitleSuffix, unsavedChanges ? "*" : "");
}

} // namespace real::editor
