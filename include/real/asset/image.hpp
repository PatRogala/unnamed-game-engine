#ifndef REAL_ASSET_IMAGE_HPP
#define REAL_ASSET_IMAGE_HPP

#include "real/asset/error.hpp"

#include <glm/ext/vector_int2.hpp>

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <vector>

namespace real::asset {

// One level of an image's mip chain: its size in pixels and its pixels as RGBA8, row by row from
// the top, with no padding between rows.
struct MipLevel {
    glm::ivec2 size{0, 0};
    std::vector<std::byte> pixels;
};

// A decoded image. Plain CPU-side data with nothing specific to the GPU
// (docs/adr/0024-stb-image-for-decoding-images.md).
struct Image {
    // The size of the largest level, mips.front().
    glm::ivec2 size{0, 0};

    // The full mip chain, largest first. Each level halves the previous one's width and height,
    // rounded down and at least 1, and the last level is 1×1. The colour channels are sRGB, and
    // the smaller levels were filtered in linear light; alpha is linear.
    std::vector<MipLevel> mips;
};

// Decodes a PNG or JPEG file's contents to RGBA8, whatever channels the file has, and generates
// its mip chain.
//
//   InvalidImage  the bytes are not a PNG or JPEG image, or are corrupt; the reason is logged
[[nodiscard]] std::expected<Image, Error> decodeImage(std::span<const std::byte> bytes);

// Reads the file at `path` and decodes it as decodeImage() does.
//
//   SourceMissing     the file does not exist
//   SourceUnreadable  the file exists but could not be read
//   InvalidImage      as for decodeImage()
[[nodiscard]] std::expected<Image, Error> loadImage(const std::filesystem::path& path);

} // namespace real::asset

#endif // REAL_ASSET_IMAGE_HPP
