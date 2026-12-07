#include "real/render/panorama.hpp"

#include "real/assert.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace real::render {

namespace {

constexpr std::size_t kChannels = 3;

float pixelLuminance(std::span<const float> pixel) {
    return luminance(glm::make_vec3(pixel.data()));
}

} // namespace

float luminance(glm::vec3 color) noexcept {
    return (0.2126F * color.x) + (0.7152F * color.y) + (0.0722F * color.z);
}

void clampLuminance(std::span<float> pixels, float ceiling) {
    REAL_ASSERT(pixels.size() % kChannels == 0, "a panorama has three floats per pixel");
    REAL_ASSERT(ceiling > 0.0F, "the luminance ceiling must be positive");
    for (std::size_t offset = 0; offset < pixels.size(); offset += kChannels) {
        const std::span pixel = pixels.subspan(offset, kChannels);
        if (const float brightness = pixelLuminance(pixel); brightness > ceiling) {
            const float scale = ceiling / brightness;
            std::ranges::for_each(pixel, [scale](float& channel) { channel *= scale; });
        }
    }
}

float upwardIlluminance(glm::ivec2 size, std::span<const float> pixels) {
    REAL_ASSERT(size.x > 0 && size.y > 0, "a panorama needs at least one pixel");
    const auto width = static_cast<std::size_t>(size.x);
    const auto height = static_cast<std::size_t>(size.y);
    REAL_ASSERT(pixels.size() == width * height * kChannels,
                "a panorama has three floats for each of its pixels");

    // Every pixel of a row spans the same angles, so the weight is the row's. A pixel between θ0
    // and θ1 from +Y, and 2π / width around it, covers (2π / width) ∫ cos θ sin θ dθ
    // = (π / width) (sin² θ1 − sin² θ0) of ∫ max(0, cos θ) dω above the horizon; below it, none.
    const double columnAngle = std::numbers::pi / static_cast<double>(width);
    const double rowAngle = std::numbers::pi / static_cast<double>(height);
    double illuminance = 0.0;
    for (std::size_t row = 0; row < height; ++row) {
        const double top = static_cast<double>(row) * rowAngle;
        if (top >= std::numbers::pi / 2.0) {
            break;
        }
        const double bottom = std::min(top + rowAngle, std::numbers::pi / 2.0);
        const double weight =
            columnAngle * ((std::sin(bottom) * std::sin(bottom)) - (std::sin(top) * std::sin(top)));
        double rowLuminance = 0.0;
        const std::span rowPixels = pixels.subspan(row * width * kChannels, width * kChannels);
        for (std::size_t offset = 0; offset < rowPixels.size(); offset += kChannels) {
            rowLuminance +=
                static_cast<double>(pixelLuminance(rowPixels.subspan(offset, kChannels)));
        }
        illuminance += rowLuminance * weight;
    }
    return static_cast<float>(illuminance);
}

} // namespace real::render
