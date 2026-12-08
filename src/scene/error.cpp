#include "real/scene/error.hpp"

#include "real/assert.hpp"

namespace real::scene {

std::string_view toString(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::FileNotFound:
        return "file not found";
    case ErrorCode::FileUnreadable:
        return "file unreadable";
    case ErrorCode::FileUnwritable:
        return "file unwritable";
    case ErrorCode::InvalidJson:
        return "invalid json";
    case ErrorCode::NewerVersion:
        return "newer version";
    case ErrorCode::MissingField:
        return "missing field";
    case ErrorCode::InvalidValue:
        return "invalid value";
    case ErrorCode::DuplicateId:
        return "duplicate id";
    case ErrorCode::IdAboveLastId:
        return "id above last id";
    }
    REAL_UNREACHABLE();
}

} // namespace real::scene
