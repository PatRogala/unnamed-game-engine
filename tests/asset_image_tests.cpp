#include "real/asset/error.hpp"
#include "real/asset/hdr_image.hpp"
#include "real/asset/image.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/ext/vector_int2.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ios>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

// Test images are encoded here, so each test states its pixels exactly instead of relying on a
// committed file. stb_image_write comes with the stb package the engine already uses.
// STBI_WRITE_NO_STDIO is not defined, although nothing here writes files: stb_image_write keeps
// its Radiance HDR encoder, stbi_write_hdr_to_func() included, behind that macro.
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace {

void appendTo(void* context, void* data, int size) {
    auto& bytes = *static_cast<std::vector<std::byte>*>(context);
    const auto* const first = static_cast<const std::byte*>(data);
    bytes.insert(bytes.end(), first, first + size);
}

// Encodes `pixels`, `channels` bytes per pixel, row by row from the top.
std::vector<std::byte> encodePng(glm::ivec2 size, int channels,
                                 std::span<const std::uint8_t> pixels) {
    std::vector<std::byte> bytes;
    const int written = stbi_write_png_to_func(appendTo, &bytes, size.x, size.y, channels,
                                               pixels.data(), size.x * channels);
    REQUIRE(written != 0);
    return bytes;
}

std::vector<std::byte> encodeJpeg(glm::ivec2 size, std::span<const std::uint8_t> rgbPixels) {
    std::vector<std::byte> bytes;
    const int written =
        stbi_write_jpg_to_func(appendTo, &bytes, size.x, size.y, 3, rgbPixels.data(), 100);
    REQUIRE(written != 0);
    return bytes;
}

std::vector<std::uint8_t> toBytes(const real::asset::MipLevel& level) {
    std::vector<std::uint8_t> values;
    values.reserve(level.pixels.size());
    for (const std::byte value : level.pixels) {
        values.push_back(std::to_integer<std::uint8_t>(value));
    }
    return values;
}

// A path in the system temporary directory that no file has, and that is removed when the object
// is destroyed if a test created a file there.
class TemporaryFilePath {
  public:
    TemporaryFilePath()
        : m_path(std::filesystem::temp_directory_path() /
                 ("real_asset_tests_" + std::to_string(std::random_device{}()) + ".png")) {}

    TemporaryFilePath(const TemporaryFilePath&) = delete;
    TemporaryFilePath& operator=(const TemporaryFilePath&) = delete;
    TemporaryFilePath(TemporaryFilePath&&) = delete;
    TemporaryFilePath& operator=(TemporaryFilePath&&) = delete;

    ~TemporaryFilePath() {
        std::error_code ignored;
        std::filesystem::remove(m_path, ignored);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return m_path;
    }

  private:
    std::filesystem::path m_path;
};

} // namespace

TEST_CASE("a PNG decodes to its size and RGBA pixels", "[asset][image]") {
    constexpr std::array<std::uint8_t, 16> kPixels{
        255, 0, 0,   255, /**/ 0,  255, 0,  128, //
        0,   0, 255, 0,   /**/ 10, 20,  30, 40,
    };

    const auto image = real::asset::decodeImage(encodePng({2, 2}, 4, kPixels));

    REQUIRE(image.has_value());
    CHECK(image->size == glm::ivec2(2, 2));
    REQUIRE_FALSE(image->mips.empty());
    CHECK(image->mips.front().size == glm::ivec2(2, 2));
    CHECK(toBytes(image->mips.front()) ==
          std::vector<std::uint8_t>(kPixels.begin(), kPixels.end()));
}

TEST_CASE("a JPEG decodes to its size and RGBA pixels", "[asset][image]") {
    // A flat colour survives JPEG compression almost exactly.
    constexpr glm::ivec2 kSize{8, 8};
    std::vector<std::uint8_t> rgb;
    for (int pixel = 0; pixel < kSize.x * kSize.y; ++pixel) {
        rgb.insert(rgb.end(), {200, 100, 50});
    }

    const auto image = real::asset::decodeImage(encodeJpeg(kSize, rgb));

    REQUIRE(image.has_value());
    CHECK(image->size == kSize);
    const std::vector<std::uint8_t> pixels = toBytes(image->mips.front());
    REQUIRE(pixels.size() == std::size_t{8} * 8 * 4);
    for (std::size_t pixel = 0; pixel < pixels.size(); pixel += 4) {
        CHECK(std::abs(pixels.at(pixel + 0) - 200) <= 2);
        CHECK(std::abs(pixels.at(pixel + 1) - 100) <= 2);
        CHECK(std::abs(pixels.at(pixel + 2) - 50) <= 2);
        CHECK(pixels.at(pixel + 3) == 255);
    }
}

TEST_CASE("a 1-channel PNG decodes to opaque grey RGBA", "[asset][image]") {
    constexpr std::array<std::uint8_t, 3> kGrey{0, 128, 255};

    const auto image = real::asset::decodeImage(encodePng({3, 1}, 1, kGrey));

    REQUIRE(image.has_value());
    CHECK(toBytes(image->mips.front()) == std::vector<std::uint8_t>{
                                              0,
                                              0,
                                              0,
                                              255, //
                                              128,
                                              128,
                                              128,
                                              255, //
                                              255,
                                              255,
                                              255,
                                              255,
                                          });
}

TEST_CASE("a 3-channel PNG decodes to opaque RGBA", "[asset][image]") {
    constexpr std::array<std::uint8_t, 6> kRgb{1, 2, 3, 250, 251, 252};

    const auto image = real::asset::decodeImage(encodePng({2, 1}, 3, kRgb));

    REQUIRE(image.has_value());
    CHECK(toBytes(image->mips.front()) == std::vector<std::uint8_t>{
                                              1,
                                              2,
                                              3,
                                              255, //
                                              250,
                                              251,
                                              252,
                                              255,
                                          });
}

TEST_CASE("mip levels halve each dimension, rounded down and at least 1, down to 1x1",
          "[asset][image]") {
    const std::vector<std::uint8_t> pixels(std::size_t{5} * 3 * 4, 255);

    const auto image = real::asset::decodeImage(encodePng({5, 3}, 4, pixels));

    REQUIRE(image.has_value());
    REQUIRE(image->mips.size() == 3);
    CHECK(image->mips.at(0).size == glm::ivec2(5, 3));
    CHECK(image->mips.at(1).size == glm::ivec2(2, 1));
    CHECK(image->mips.at(2).size == glm::ivec2(1, 1));
    CHECK(image->mips.at(0).pixels.size() == std::size_t{5} * 3 * 4);
    CHECK(image->mips.at(1).pixels.size() == std::size_t{2} * 1 * 4);
    CHECK(image->mips.at(2).pixels.size() == std::size_t{1} * 1 * 4);
}

TEST_CASE("a 1x1 image is its own whole mip chain", "[asset][image]") {
    constexpr std::array<std::uint8_t, 4> kPixel{9, 8, 7, 6};

    const auto image = real::asset::decodeImage(encodePng({1, 1}, 4, kPixel));

    REQUIRE(image.has_value());
    CHECK(image->mips.size() == 1);
}

TEST_CASE("mip levels are filtered in linear light", "[asset][image]") {
    // Half black and half white is 0.5 in linear light, which is 188 in sRGB. Averaging the sRGB
    // values directly would give 128, a much darker grey.
    constexpr std::array<std::uint8_t, 16> kChecker{
        0,   0,   0,   255, /**/ 255, 255, 255, 255, //
        255, 255, 255, 255, /**/ 0,   0,   0,   255,
    };

    const auto image = real::asset::decodeImage(encodePng({2, 2}, 4, kChecker));

    REQUIRE(image.has_value());
    REQUIRE(image->mips.size() == 2);
    const std::vector<std::uint8_t> grey = toBytes(image->mips.at(1));
    REQUIRE(grey.size() == 4);
    for (std::size_t channel = 0; channel < 3; ++channel) {
        CHECK(std::abs(grey.at(channel) - 188) <= 1);
    }
    CHECK(grey.at(3) == 255);
}

TEST_CASE("an image decodes as sRGB unless told otherwise", "[asset][image]") {
    constexpr std::array<std::uint8_t, 4> kPixel{10, 20, 30, 255};

    const auto image = real::asset::decodeImage(encodePng({1, 1}, 4, kPixel));

    REQUIRE(image.has_value());
    CHECK(image->encoding == real::asset::ColorEncoding::Srgb);
}

TEST_CASE("mip levels of a linear image average each channel on its own, alpha included",
          "[asset][image]") {
    // Numbers rather than colour, such as roughness in green and metallic in blue: half 0 and
    // half 255 is 128 (or 127), and alpha does not weight the others, so the transparent texels'
    // red counts as much as the opaque ones'.
    constexpr std::array<std::uint8_t, 16> kChecker{
        0,   0,   255, 0,   /**/ 255, 255, 0,   255, //
        255, 255, 0,   255, /**/ 0,   0,   255, 0,
    };

    const auto image = real::asset::decodeImage(encodePng({2, 2}, 4, kChecker),
                                                real::asset::ColorEncoding::Linear);

    REQUIRE(image.has_value());
    CHECK(image->encoding == real::asset::ColorEncoding::Linear);
    REQUIRE(image->mips.size() == 2);
    const std::vector<std::uint8_t> average = toBytes(image->mips.at(1));
    REQUIRE(average.size() == 4);
    for (const std::uint8_t channel : average) {
        CHECK(std::abs(channel - 128) <= 1);
    }
}

TEST_CASE("bytes that are not an image are an invalid image", "[asset][image]") {
    constexpr std::array<std::byte, 6> kGarbage{std::byte{0x12}, std::byte{0x34}, std::byte{0x56},
                                                std::byte{0x78}, std::byte{0x9a}, std::byte{0xbc}};

    CHECK(real::asset::decodeImage(kGarbage).error() == real::asset::Error::InvalidImage);
    CHECK(real::asset::decodeImage({}).error() == real::asset::Error::InvalidImage);
}

TEST_CASE("a PNG cut short is an invalid image", "[asset][image]") {
    const std::vector<std::uint8_t> pixels(std::size_t{4} * 4 * 4, 77);
    std::vector<std::byte> bytes = encodePng({4, 4}, 4, pixels);
    bytes.resize(bytes.size() / 2);

    CHECK(real::asset::decodeImage(bytes).error() == real::asset::Error::InvalidImage);
}

TEST_CASE("loadImage decodes the file at a path", "[asset][image]") {
    constexpr std::array<std::uint8_t, 4> kPixel{1, 2, 3, 4};
    const std::vector<std::byte> bytes = encodePng({1, 1}, 4, kPixel);
    const TemporaryFilePath file;
    {
        std::ofstream stream(file.path(), std::ios::binary);
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }

    const auto image = real::asset::loadImage(file.path());

    REQUIRE(image.has_value());
    CHECK(toBytes(image->mips.front()) == std::vector<std::uint8_t>{1, 2, 3, 4});
}

TEST_CASE("loadImage reports a missing file as a missing source", "[asset][image]") {
    const TemporaryFilePath missing;

    CHECK(real::asset::loadImage(missing.path()).error() == real::asset::Error::SourceMissing);
}

TEST_CASE("loadImage reports a path it cannot read as an unreadable source", "[asset][image]") {
    CHECK(real::asset::loadImage(std::filesystem::temp_directory_path()).error() ==
          real::asset::Error::SourceUnreadable);
}

namespace {

using namespace std::string_view_literals;

const std::filesystem::path kAssets{REAL_ASSETS_DIR};

// Encodes `rgbPixels`, three floats per pixel, row by row from the top, as a Radiance HDR file.
std::vector<std::byte> encodeHdr(glm::ivec2 size, std::span<const float> rgbPixels) {
    std::vector<std::byte> bytes;
    const int written =
        stbi_write_hdr_to_func(appendTo, &bytes, size.x, size.y, 3, rgbPixels.data());
    REQUIRE(written != 0);
    return bytes;
}

void checkIsPanorama(const real::asset::HdrImage& image) {
    CHECK(image.size.x == 2 * image.size.y);
    REQUIRE(image.pixels.size() ==
            static_cast<std::size_t>(image.size.x) * static_cast<std::size_t>(image.size.y) * 3);
    CHECK(std::ranges::all_of(image.pixels,
                              [](float value) { return std::isfinite(value) && value >= 0.0F; }));
}

} // namespace

TEST_CASE("a Radiance HDR image decodes to its size and linear float pixels", "[asset][hdr]") {
    // Radiance HDR stores an 8-bit mantissa per channel with an exponent shared by the pixel, so
    // these values, each a small multiple of a power of two no smaller than 1/128 of the pixel's
    // largest, survive exactly. Values above 1 are the point of the format.
    constexpr std::array<float, 18> kPixels{
        1.0F,   0.5F,    0.25F, /**/ 4.0F,  2.0F, 0.0F, /**/ 0.0F, 0.0F, 0.0F, //
        0.125F, 0.0625F, 1.0F,  /**/ 96.0F, 3.0F, 1.5F, /**/ 0.5F, 0.5F, 0.5F,
    };

    const auto image = real::asset::decodeHdrImage(encodeHdr({3, 2}, kPixels));

    REQUIRE(image.has_value());
    CHECK(image->size == glm::ivec2(3, 2));
    CHECK(image->pixels == std::vector<float>(kPixels.begin(), kPixels.end()));
}

TEST_CASE("a wide Radiance HDR image, stored run-length encoded, decodes row by row from the top",
          "[asset][hdr]") {
    // Rows 8 to 32767 pixels wide are stored run-length encoded, as real panoramas are.
    constexpr glm::ivec2 kSize{16, 2};
    std::vector<float> pixels;
    for (int y = 0; y < kSize.y; ++y) {
        for (int x = 0; x < kSize.x; ++x) {
            const float value = y == 0 ? static_cast<float>(x) : 1000.0F;
            pixels.insert(pixels.end(), {value, value, value});
        }
    }

    const auto image = real::asset::decodeHdrImage(encodeHdr(kSize, pixels));

    REQUIRE(image.has_value());
    CHECK(image->size == kSize);
    CHECK(image->pixels == pixels);
}

TEST_CASE("the sample panoramas are 2:1 with finite, non-negative pixels", "[asset][hdr]") {
    for (const char* const name : {"qwantani_noon_puresky_2k.hdr", "studio_small_09_2k.hdr"}) {
        CAPTURE(name);
        const auto image = real::asset::loadHdrImage(kAssets / name);

        REQUIRE(image.has_value());
        checkIsPanorama(*image);
    }
}

TEST_CASE("the sunny panorama's sun is far brighter than 1", "[asset][hdr]") {
    const auto image = real::asset::loadHdrImage(kAssets / "qwantani_noon_puresky_2k.hdr");

    REQUIRE(image.has_value());
    CHECK(std::ranges::max(image->pixels) > 1000.0F);
}

TEST_CASE("bytes that are not a Radiance HDR image are an invalid image", "[asset][hdr]") {
    constexpr std::array<std::byte, 6> kGarbage{std::byte{0x12}, std::byte{0x34}, std::byte{0x56},
                                                std::byte{0x78}, std::byte{0x9a}, std::byte{0xbc}};

    CHECK(real::asset::decodeHdrImage(kGarbage).error() == real::asset::Error::InvalidImage);
    CHECK(real::asset::decodeHdrImage({}).error() == real::asset::Error::InvalidImage);
}

TEST_CASE("a Radiance HDR image with corrupt run-length data is an invalid image", "[asset][hdr]") {
    // A run-length encoded row of 8 pixels whose first run has a length of 0.
    constexpr std::string_view kFile =
        "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 8\n\x02\x02\x00\x08\x00"sv;
    const auto bytes = std::as_bytes(std::span(kFile));

    CHECK(real::asset::decodeHdrImage(bytes).error() == real::asset::Error::InvalidImage);
}

TEST_CASE("a Radiance HDR header with a format other than RGBE is an invalid image",
          "[asset][hdr]") {
    constexpr std::string_view kFile =
        "#?RADIANCE\nFORMAT=32-bit_rle_xyze\n\n-Y 1 +X 1\n\x80\x80\x80\x81";
    const auto bytes = std::as_bytes(std::span(kFile));

    CHECK(real::asset::decodeHdrImage(bytes).error() == real::asset::Error::InvalidImage);
}

TEST_CASE("a PNG is not a Radiance HDR image", "[asset][hdr]") {
    constexpr std::array<std::uint8_t, 4> kPixel{255, 255, 255, 255};

    CHECK(real::asset::decodeHdrImage(encodePng({1, 1}, 4, kPixel)).error() ==
          real::asset::Error::InvalidImage);
}

TEST_CASE("a Radiance HDR image is not a PNG or JPEG image", "[asset][hdr]") {
    constexpr std::array<float, 3> kPixel{2.0F, 1.0F, 0.5F};

    CHECK(real::asset::decodeImage(encodeHdr({1, 1}, kPixel)).error() ==
          real::asset::Error::InvalidImage);
}

TEST_CASE("loadHdrImage reports a missing file as a missing source", "[asset][hdr]") {
    const TemporaryFilePath missing;

    CHECK(real::asset::loadHdrImage(missing.path()).error() == real::asset::Error::SourceMissing);
}

TEST_CASE("loadHdrImage reports a path it cannot read as an unreadable source", "[asset][hdr]") {
    CHECK(real::asset::loadHdrImage(std::filesystem::temp_directory_path()).error() ==
          real::asset::Error::SourceUnreadable);
}

TEST_CASE("every asset error has a description", "[asset]") {
    for (const real::asset::Error error :
         {real::asset::Error::SourceMissing, real::asset::Error::SourceUnreadable,
          real::asset::Error::InvalidImage, real::asset::Error::InvalidModel,
          real::asset::Error::InvalidGeometry, real::asset::Error::ResourceUnreadable}) {
        CHECK_FALSE(real::asset::toString(error).empty());
    }
}
