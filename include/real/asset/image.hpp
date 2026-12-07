#ifndef REAL_ASSET_IMAGE_HPP
#define REAL_ASSET_IMAGE_HPP

#include "real/asset/error.hpp"

#include <glm/ext/vector_int2.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <vector>

namespace real::asset {

// What an image's red, green and blue channels hold, which decides how its smaller mip levels are
// filtered and how the GPU reads it.
enum class ColorEncoding : std::uint8_t {
    // sRGB-encoded colour, such as a base colour texture. Smaller levels are filtered in linear
    // light, and colour is weighted by alpha, so that transparent texels do not bleed into their
    // neighbours.
    Srgb,
    // Linear numbers that are not a colour, such as glTF's metallic and roughness. Smaller levels
    // average each channel on its own, alpha included, since alpha is not coverage here either.
    Linear,
};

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

    // What the red, green and blue channels hold; alpha is always linear.
    ColorEncoding encoding = ColorEncoding::Srgb;

    // The full mip chain, largest first. Each level halves the previous one's width and height,
    // rounded down and at least 1, and the last level is 1×1. The smaller levels were filtered as
    // the encoding says.
    std::vector<MipLevel> mips;
};

// Decodes a PNG or JPEG file's contents to RGBA8, whatever channels the file has, and generates
// its mip chain, filtered as the encoding says. The file itself does not say what its channels
// hold; the caller knows from what the image is for.
//
//   InvalidImage  the bytes are not a PNG or JPEG image, or are corrupt; the reason is logged
[[nodiscard]] std::expected<Image, Error> decodeImage(std::span<const std::byte> bytes,
                                                      ColorEncoding encoding = ColorEncoding::Srgb);

// Reads the file at `path` and decodes it as decodeImage() does.
//
//   SourceMissing     the file does not exist
//   SourceUnreadable  the file exists but could not be read
//   InvalidImage      as for decodeImage()
[[nodiscard]] std::expected<Image, Error> loadImage(const std::filesystem::path& path,
                                                    ColorEncoding encoding = ColorEncoding::Srgb);

} // namespace real::asset

#endif // REAL_ASSET_IMAGE_HPP
