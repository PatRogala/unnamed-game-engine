#include "real/tool_ui/error.hpp"

#include "real/assert.hpp"

namespace real::tool_ui {

std::string_view toString(Error error) noexcept {
    switch (error) {
    case Error::InitFailed:
        return "init failed";
    }
    REAL_UNREACHABLE();
}

} // namespace real::tool_ui
