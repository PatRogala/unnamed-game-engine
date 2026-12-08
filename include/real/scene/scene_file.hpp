#ifndef REAL_SCENE_SCENE_FILE_HPP
#define REAL_SCENE_SCENE_FILE_HPP

#include "real/scene/error.hpp"
#include "real/scene/scene.hpp"

#include <expected>
#include <filesystem>

// Scene files (see CONTEXT.md and docs/adr/0032-saving-and-loading-scenes.md) are UTF-8 JSON,
// indented so that diffs are readable:
//
//   {
//       "version": 1,
//       "lastId": 3,
//       "objects": [
//           {
//               "id": 1,
//               "name": "Crate",
//               "model": "models/crate.glb",
//               "transform": [1.0, 0.0, 0.0, 0.0, ...]
//           }
//       ],
//       "lighting": {
//           "light": { "elevation", "azimuth", "color", "illuminance" },
//           "ambient": { "skyColor", "skyLuminance", "groundColor", "groundLuminance" },
//           "environment": { "panorama", "yaw", "shown", "illuminance", "luminanceCeiling" },
//           "ev100": 15.0
//       }
//   }
//
// Objects are in the scene's order. A transform is its matrix's 16 floats, column by column, as
// GLM stores it, each written so that it reads back bit for bit. Colours are arrays of 3 numbers,
// and every other value is as Lighting holds it; a panorama of null is none.
//
// A model path is written relative to the scene file's folder, with forward slashes, or absolute
// if it cannot be made relative, such as one on another drive. Members other than these are
// ignored when loading.

namespace real::scene {

// Writes scene to the file at path, replacing it if there is one. The write is atomic: a failure or
// a crash leaves the old file whole. Gives FileUnwritable on failure.
[[nodiscard]] std::expected<void, Error> save(const Scene& scene,
                                              const std::filesystem::path& path);

// The scene the file at path holds. Model paths come back absolute and normalized, resolved against
// the file's folder. The file is refused whole, with every error code but FileUnwritable, when it
// cannot be read, is newer than version 1, or holds anything this format does not allow.
[[nodiscard]] std::expected<Scene, Error> load(const std::filesystem::path& path);

} // namespace real::scene

#endif // REAL_SCENE_SCENE_FILE_HPP
