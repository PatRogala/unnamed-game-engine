#include "real/render/error.hpp"

#include "real/assert.hpp"

namespace real::render {

std::string_view toString(Error error) noexcept {
    switch (error) {
    case Error::NoSuitableAdapter:
        return "no suitable adapter";
    case Error::DeviceCreationFailed:
        return "device creation failed";
    case Error::SwapChainCreationFailed:
        return "swap chain creation failed";
    case Error::PipelineCreationFailed:
        return "pipeline creation failed";
    case Error::ResourceCreationFailed:
        return "resource creation failed";
    case Error::DeviceLost:
        return "device lost";
    case Error::FrameFailed:
        return "frame failed";
    }
    REAL_UNREACHABLE();
}

} // namespace real::render
