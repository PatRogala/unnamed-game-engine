#ifndef REAL_ASSET_HDR_IMAGE_HPP
#define REAL_ASSET_HDR_IMAGE_HPP

#include "real/asset/error.hpp"

#include <glm/ext/vector_int2.hpp>

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <vector>

namespace real::asset {

// A decoded high dynamic range image, such as an equirectangular panorama of an environment
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md). Unlike Image it holds linear
// light with no upper bound, as floats, and only one level: whatever consumes it builds its own
// mips. Plain CPU-side data with nothing specific to the GPU.
struct HdrImage {
    glm::ivec2 size{0, 0};

    // Linear RGB, three floats per pixel, row by row from the top, with no padding between rows.
    std::vector<float> pixels;
};

// Decodes a Radiance HDR (.hdr) file's contents to linear float RGB. Only Radiance HDR is
// accepted: an 8-bit image such as a PNG is not stretched into floats. stb_image does not notice
// a file cut short: the pixels it is missing decode as black.
//
//   InvalidImage  the bytes are not a Radiance HDR image, or are corrupt; the reason is logged
[[nodiscard]] std::expected<HdrImage, Error> decodeHdrImage(std::span<const std::byte> bytes);

// Reads the file at `path` and decodes it as decodeHdrImage() does.
//
//   SourceMissing     the file does not exist
//   SourceUnreadable  the file exists but could not be read
//   InvalidImage      as for decodeHdrImage()
[[nodiscard]] std::expected<HdrImage, Error> loadHdrImage(const std::filesystem::path& path);

} // namespace real::asset

#endif // REAL_ASSET_HDR_IMAGE_HPP
