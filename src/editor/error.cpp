#include "real/editor/error.hpp"

#include "real/assert.hpp"

namespace real::editor {

std::string_view toString(Error error) noexcept {
    switch (error) {
    case Error::ModelMissing:
        return "model missing";
    case Error::ModelUnreadable:
        return "model unreadable";
    case Error::InvalidModel:
        return "invalid model";
    case Error::NothingToDraw:
        return "nothing to draw";
    case Error::GpuResourceFailed:
        return "GPU resource failed";
    }
    REAL_UNREACHABLE();
}

} // namespace real::editor
