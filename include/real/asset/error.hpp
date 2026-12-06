#ifndef REAL_ASSET_ERROR_HPP
#define REAL_ASSET_ERROR_HPP

#include <cstdint>
#include <string_view>

namespace real::asset {

// The recoverable failures the asset subsystem reports. Failures of the io subsystem are restated
// as SourceMissing or SourceUnreadable; see docs/conventions.md#errors.
enum class Error : std::uint8_t {
    SourceMissing,
    SourceUnreadable,
    InvalidImage,
    InvalidModel,
    InvalidGeometry,
    ResourceUnreadable,
};

// A short lowercase description, such as "source missing", for log messages.
[[nodiscard]] std::string_view toString(Error error) noexcept;

} // namespace real::asset

#endif // REAL_ASSET_ERROR_HPP
