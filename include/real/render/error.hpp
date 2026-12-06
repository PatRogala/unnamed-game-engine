#ifndef REAL_RENDER_ERROR_HPP
#define REAL_RENDER_ERROR_HPP

#include <cstdint>
#include <string_view>

namespace real::render {

// The recoverable failures the render subsystem reports. The details, such as why each adapter
// was rejected or which Direct3D call failed and its HRESULT, are logged under the Render log
// category where they happen.
enum class Error : std::uint8_t {
    NoSuitableAdapter,
    DeviceCreationFailed,
    SwapChainCreationFailed,
    PipelineCreationFailed,
    ResourceCreationFailed,
    DeviceLost,
    FrameFailed,
};

// A short lowercase description, such as "no suitable adapter", for log messages.
[[nodiscard]] std::string_view toString(Error error) noexcept;

} // namespace real::render

#endif // REAL_RENDER_ERROR_HPP
