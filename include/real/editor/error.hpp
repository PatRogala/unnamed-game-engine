#ifndef REAL_EDITOR_ERROR_HPP
#define REAL_EDITOR_ERROR_HPP

#include <cstdint>
#include <string_view>

namespace real::editor {

// The recoverable failures the editor subsystem reports. Failures of the asset and render
// subsystems are restated in the editor's terms; see docs/conventions.md#errors.
enum class Error : std::uint8_t {
    // The model file does not exist.
    ModelMissing,
    // The model file, or a file it refers to, exists but could not be read.
    ModelUnreadable,
    // The model file, or an image it refers to, is not valid.
    InvalidModel,
    // The model places no mesh with triangles.
    NothingToDraw,
    // A mesh or a texture of the model could not be created on the GPU.
    GpuResourceFailed,
};

// A short lowercase description, such as "model missing", for log messages and the tool UI.
[[nodiscard]] std::string_view toString(Error error) noexcept;

} // namespace real::editor

#endif // REAL_EDITOR_ERROR_HPP
