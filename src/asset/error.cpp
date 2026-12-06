#include "real/asset/error.hpp"

#include "real/assert.hpp"

namespace real::asset {

std::string_view toString(Error error) noexcept {
    switch (error) {
    case Error::SourceMissing:
        return "source missing";
    case Error::SourceUnreadable:
        return "source unreadable";
    case Error::InvalidImage:
        return "invalid image";
    case Error::InvalidModel:
        return "invalid model";
    case Error::InvalidGeometry:
        return "invalid geometry";
    case Error::ResourceUnreadable:
        return "resource unreadable";
    }
    REAL_UNREACHABLE();
}

} // namespace real::asset
