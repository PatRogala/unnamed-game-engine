#include "real/render/panorama.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/vector_int2.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <numbers>
#include <span>
#include <vector>

// What the renderer works out on the CPU before it makes an environment of a panorama
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md), checked without a GPU.

namespace {

using Catch::Matchers::WithinRel;

// A panorama of the given size whose every pixel is the given colour.
std::vector<float> uniformPanorama(glm::ivec2 size, glm::vec3 color) {
    std::vector<float> pixels;
    pixels.reserve(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * 3);
    for (int pixel = 0; pixel < size.x * size.y; ++pixel) {
        pixels.insert(pixels.end(), {color.x, color.y, color.z});
    }
    return pixels;
}

glm::vec3 pixelAt(std::span<const float> pixels, std::size_t index) {
    return glm::make_vec3(pixels.subspan(index * 3, 3).data());
}

} // namespace

TEST_CASE("Luminance weighs the sRGB primaries as BT.709 does", "[render][panorama]") {
    CHECK_THAT(real::render::luminance({1.0F, 1.0F, 1.0F}), WithinRel(1.0F, 1e-6F));
    CHECK_THAT(real::render::luminance({1.0F, 0.0F, 0.0F}), WithinRel(0.2126F, 1e-6F));
    CHECK_THAT(real::render::luminance({0.0F, 1.0F, 0.0F}), WithinRel(0.7152F, 1e-6F));
    CHECK_THAT(real::render::luminance({0.0F, 0.0F, 1.0F}), WithinRel(0.0722F, 1e-6F));
}

TEST_CASE("A uniform panorama of L nits gives a surface facing up pi times L lux",
          "[render][panorama]") {
    // An odd height puts the horizon inside a row, which then counts only above it.
    const glm::ivec2 size = GENERATE(glm::ivec2{64, 32}, glm::ivec2{7, 7}, glm::ivec2{1, 1});
    const glm::vec3 color{2.0F, 3.0F, 5.0F};
    const std::vector<float> pixels = uniformPanorama(size, color);

    const float expected = std::numbers::pi_v<float> * real::render::luminance(color);
    CHECK_THAT(real::render::upwardIlluminance(size, pixels), WithinRel(expected, 1e-5F));
}

TEST_CASE("A panorama whose lower half is black gives a surface facing up as much as a uniform one",
          "[render][panorama]") {
    const glm::ivec2 size{64, 32};
    const glm::vec3 color{2.0F, 3.0F, 5.0F};
    const std::vector<float> uniform = uniformPanorama(size, color);
    std::vector<float> upperHalf = uniform;
    std::ranges::fill(std::span{upperHalf}.subspan(upperHalf.size() / 2), 0.0F);

    CHECK_THAT(real::render::upwardIlluminance(size, upperHalf),
               WithinRel(real::render::upwardIlluminance(size, uniform), 1e-6F));
}

TEST_CASE("Only light from above the horizon reaches a surface facing up", "[render][panorama]") {
    const glm::ivec2 size{64, 32};
    std::vector<float> lowerHalf = uniformPanorama(size, {2.0F, 3.0F, 5.0F});
    std::ranges::fill(std::span{lowerHalf}.first(lowerHalf.size() / 2), 0.0F);

    CHECK(real::render::upwardIlluminance(size, lowerHalf) == 0.0F);
}

TEST_CASE("Clamping scales a pixel above the ceiling to its luminance, keeping its hue, and leaves "
          "the others",
          "[render][panorama]") {
    const glm::ivec2 size{4, 2};
    const glm::vec3 dim{0.5F, 1.0F, 2.0F};
    std::vector<float> pixels = uniformPanorama(size, dim);
    // The sun: far brighter than the ceiling, with more red than blue.
    const glm::vec3 sun{4000.0F, 3000.0F, 1000.0F};
    constexpr std::size_t kSunIndex = 5;
    std::ranges::copy(std::array{sun.x, sun.y, sun.z},
                      std::span{pixels}.subspan(kSunIndex * 3).begin());

    constexpr float kCeiling = 10.0F;
    REQUIRE(real::render::luminance(dim) < kCeiling);
    real::render::clampLuminance(pixels, kCeiling);

    const glm::vec3 clamped = pixelAt(pixels, kSunIndex);
    CHECK_THAT(real::render::luminance(clamped), WithinRel(kCeiling, 1e-5F));
    CHECK_THAT(clamped.x / clamped.z, WithinRel(sun.x / sun.z, 1e-5F));
    CHECK_THAT(clamped.y / clamped.z, WithinRel(sun.y / sun.z, 1e-5F));
    for (std::size_t index = 0; index < 8; ++index) {
        if (index != kSunIndex) {
            CAPTURE(index);
            CHECK(pixelAt(pixels, index) == dim);
        }
    }
}

TEST_CASE("A panorama scaled by the requested illuminance over its own measures as requested",
          "[render][panorama]") {
    // Brighter towards the top and with a sun, so that the measurement is not of one colour.
    const glm::ivec2 size{32, 16};
    std::vector<float> pixels;
    for (int row = 0; row < size.y; ++row) {
        for (int column = 0; column < size.x; ++column) {
            const float brightness = static_cast<float>(size.y - row) * 0.1F;
            pixels.insert(pixels.end(), {brightness, brightness * 1.2F, brightness * 1.5F});
        }
    }
    // One pixel, in the fourth row, as bright as a sun.
    constexpr std::size_t kSunOffset = ((std::size_t{3} * 32) + 7) * 3;
    pixels.at(kSunOffset) = 500.0F;
    constexpr float kRequested = 16'000.0F;

    const float scale = kRequested / real::render::upwardIlluminance(size, pixels);
    std::ranges::for_each(pixels, [scale](float& value) { value *= scale; });

    CHECK_THAT(real::render::upwardIlluminance(size, pixels), WithinRel(kRequested, 1e-5F));
}
