#include "real/platform/error.hpp"

#include "real/assert.hpp"

namespace real::platform {

std::string_view toString(Error error) noexcept {
    switch (error) {
    case Error::InitFailed:
        return "init failed";
    case Error::WindowCreationFailed:
        return "window creation failed";
    case Error::MouseCaptureFailed:
        return "mouse capture failed";
    case Error::ExecutableDirectoryUnknown:
        return "executable directory unknown";
    }
    REAL_UNREACHABLE();
}

} // namespace real::platform
