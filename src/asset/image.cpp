#include "real/asset/image.hpp"

#include "real/assert.hpp"
#include "real/io/file.hpp"
#include "real/log.hpp"

#include <glm/common.hpp>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

// The one translation unit that compiles stb's implementations
// (docs/adr/0024-stb-image-for-decoding-images.md). Only the PNG, JPEG and Radiance HDR decoders
// are built, and stb never opens files itself: loadImage() and loadHdrImage() read them through
// real::io. src/asset/hdr_image.cpp uses the HDR decoder.
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_HDR
#define STBI_NO_STDIO
#define STBI_FAILURE_USERMSG
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

// stb_image_resize2 fails only when its arguments are invalid or it cannot allocate. Allocating
// with operator new turns the second into std::bad_alloc, which the engine treats as fatal like any
// other (docs/conventions.md#errors), so a null result can only mean a programmer error.
// NOLINTBEGIN(cppcoreguidelines-macro-usage): stb is configured only through these macros.
#define STBIR_MALLOC(size, userData) ((void)(userData), ::operator new(size))
#define STBIR_FREE(pointer, userData) ((void)(userData), ::operator delete(pointer))
// NOLINTEND(cppcoreguidelines-macro-usage)
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <stb_image_resize2.h>

namespace real::asset {
namespace {

constexpr int kChannels = 4;

struct StbImageFree {
    void operator()(stbi_uc* pixels) const noexcept {
        stbi_image_free(pixels);
    }
};

using StbPixels = std::unique_ptr<stbi_uc, StbImageFree>;

std::size_t byteCount(glm::ivec2 size) {
    return static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * kChannels;
}

MipLevel halve(const MipLevel& previous, ColorEncoding encoding) {
    MipLevel level{.size = glm::max(previous.size / 2, glm::ivec2(1)), .pixels = {}};
    level.pixels.resize(byteCount(level.size));

    const auto* const source = reinterpret_cast<const unsigned char*>(previous.pixels.data());
    auto* const destination = reinterpret_cast<unsigned char*>(level.pixels.data());
    // The sRGB variant converts to linear light before filtering and back afterwards, so a
    // black and white checker averages to a mid grey rather than to a dark one. STBIR_RGBA
    // weights colour by alpha, so transparent texels do not bleed their colour into their
    // neighbours; STBIR_4CHANNEL treats the four channels alike.
    const unsigned char* const resized =
        encoding == ColorEncoding::Srgb
            ? stbir_resize_uint8_srgb(source, previous.size.x, previous.size.y, 0, destination,
                                      level.size.x, level.size.y, 0, STBIR_RGBA)
            : stbir_resize_uint8_linear(source, previous.size.x, previous.size.y, 0, destination,
                                        level.size.x, level.size.y, 0, STBIR_4CHANNEL);
    REAL_ASSERT(resized != nullptr, "stb_image_resize2 rejected the mip level's arguments");
    return level;
}

} // namespace

std::expected<Image, Error> decodeImage(std::span<const std::byte> bytes, ColorEncoding encoding) {
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        REAL_LOG_ERROR(Asset, "cannot decode image: {} bytes is more than stb_image accepts",
                       bytes.size());
        return std::unexpected(Error::InvalidImage);
    }

    // stb would otherwise squeeze a Radiance HDR file into 8 bits, guessing a gamma; HDR images
    // are decodeHdrImage()'s.
    if (stbi_is_hdr_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                                static_cast<int>(bytes.size())) != 0) {
        REAL_LOG_ERROR(Asset, "cannot decode image: a Radiance HDR file is not a PNG or JPEG");
        return std::unexpected(Error::InvalidImage);
    }

    int width = 0;
    int height = 0;
    int fileChannels = 0;
    const StbPixels decoded(stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                                                  static_cast<int>(bytes.size()), &width, &height,
                                                  &fileChannels, kChannels));
    if (!decoded) {
        REAL_LOG_ERROR(Asset, "cannot decode image: {}", stbi_failure_reason());
        return std::unexpected(Error::InvalidImage);
    }

    MipLevel base{.size = {width, height}, .pixels = {}};
    base.pixels.resize(byteCount(base.size));
    std::copy_n(reinterpret_cast<const std::byte*>(decoded.get()), base.pixels.size(),
                base.pixels.begin());

    Image image{.size = base.size, .encoding = encoding, .mips = {}};
    image.mips.push_back(std::move(base));
    while (image.mips.back().size != glm::ivec2(1, 1)) {
        MipLevel next = halve(image.mips.back(), encoding);
        image.mips.push_back(std::move(next));
    }
    return image;
}

std::expected<Image, Error> loadImage(const std::filesystem::path& path, ColorEncoding encoding) {
    return io::readFile(path)
        .transform_error([](io::Error error) {
            return error == io::Error::NotFound ? Error::SourceMissing : Error::SourceUnreadable;
        })
        .and_then(
            [&](const std::vector<std::byte>& bytes) { return decodeImage(bytes, encoding); });
}

} // namespace real::asset
