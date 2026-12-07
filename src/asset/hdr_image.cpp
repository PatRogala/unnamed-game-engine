#include "real/asset/hdr_image.hpp"

#include "real/io/file.hpp"
#include "real/log.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <memory>
#include <vector>

// stb's implementation is compiled in src/asset/image.cpp
// (docs/adr/0024-stb-image-for-decoding-images.md); this file uses only its declarations.
#include <stb_image.h>

namespace real::asset {
namespace {

constexpr int kChannels = 3;

struct StbImageFree {
    void operator()(float* pixels) const noexcept {
        stbi_image_free(pixels);
    }
};

using StbPixels = std::unique_ptr<float, StbImageFree>;

} // namespace

std::expected<HdrImage, Error> decodeHdrImage(std::span<const std::byte> bytes) {
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        REAL_LOG_ERROR(Asset, "cannot decode HDR image: {} bytes is more than stb_image accepts",
                       bytes.size());
        return std::unexpected(Error::InvalidImage);
    }

    const auto* const data = reinterpret_cast<const stbi_uc*>(bytes.data());
    const auto length = static_cast<int>(bytes.size());
    // stbi_loadf() would also accept a PNG or JPEG, guessing a gamma to stretch its 8-bit values
    // into linear floats. A panorama's brightness is measured from its pixels
    // (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md), so a guess is not good
    // enough: only files that store floats are accepted.
    if (stbi_is_hdr_from_memory(data, length) == 0) {
        REAL_LOG_ERROR(Asset, "cannot decode HDR image: not a Radiance HDR file");
        return std::unexpected(Error::InvalidImage);
    }

    int width = 0;
    int height = 0;
    int fileChannels = 0;
    const StbPixels decoded(
        stbi_loadf_from_memory(data, length, &width, &height, &fileChannels, kChannels));
    if (!decoded) {
        REAL_LOG_ERROR(Asset, "cannot decode HDR image: {}", stbi_failure_reason());
        return std::unexpected(Error::InvalidImage);
    }

    HdrImage image{.size = {width, height}, .pixels = {}};
    image.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) *
                        kChannels);
    std::copy_n(decoded.get(), image.pixels.size(), image.pixels.begin());
    return image;
}

std::expected<HdrImage, Error> loadHdrImage(const std::filesystem::path& path) {
    return io::readFile(path)
        .transform_error([](io::Error error) {
            return error == io::Error::NotFound ? Error::SourceMissing : Error::SourceUnreadable;
        })
        .and_then([](const std::vector<std::byte>& bytes) { return decodeHdrImage(bytes); });
}

} // namespace real::asset
