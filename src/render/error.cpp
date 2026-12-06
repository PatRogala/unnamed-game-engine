#include "real/render/error.hpp"

#include "real/assert.hpp"

namespace real::render {

std::string_view toString(Error error) noexcept {
    switch (error) {
    case Error::NoSuitableAdapter:
        return "no suitable adapter";
    case Error::DeviceCreationFailed:
        return "device creation failed";
    }
    REAL_UNREACHABLE();
}

} // namespace real::render
