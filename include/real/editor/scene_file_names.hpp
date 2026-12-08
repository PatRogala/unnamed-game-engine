#ifndef REAL_EDITOR_SCENE_FILE_NAMES_HPP
#define REAL_EDITOR_SCENE_FILE_NAMES_HPP

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace real::editor {

// How a scene file's name ends (docs/adr/0032-saving-and-loading-scenes.md).
inline constexpr std::string_view kSceneFileExtension = ".scene.json";

// Whether the file name at the end of path ends in .scene.json, in any case, as Windows treats
// file names.
[[nodiscard]] bool isSceneFile(const std::filesystem::path& path);

// path, chosen in the save-file dialog, made to end in .scene.json: unchanged if it does; with
// ".json" added if it ends in ".scene", or ".scene" put before it if it ends in ".json"; and
// otherwise with all of ".scene.json" added.
[[nodiscard]] std::filesystem::path withSceneFileExtension(std::filesystem::path path);

// What the editor calls the scene in sceneFile: the file's name, or "Untitled" for a scene never
// saved.
[[nodiscard]] std::string sceneName(const std::optional<std::filesystem::path>& sceneFile);

// The editor window's title: the scene's name, as sceneName() gives it, and a * at the end while it
// has unsaved changes.
[[nodiscard]] std::string editorWindowTitle(const std::optional<std::filesystem::path>& sceneFile,
                                            bool unsavedChanges);

} // namespace real::editor

#endif // REAL_EDITOR_SCENE_FILE_NAMES_HPP
