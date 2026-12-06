#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"
#include "real/render/renderer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/common.hpp>
#include <glm/gtc/color_space.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>

// These tests present to a real window on the desktop and need a GPU that meets the engine's
// baseline (docs/adr/0010-graphics-device-initialization.md), so they carry the gpu label that CI
// leaves out.

namespace {

// The bytes a linear colour should become in the back buffer: sRGB-encoded by the back buffer's
// view (docs/adr/0011-presenting-to-the-window.md). GLM's encoding stands in for the GPU's.
glm::ivec4 expectedBytes(glm::vec4 linear) {
    const glm::vec3 encoded = glm::convertLinearToSRGB(glm::vec3{linear});
    return glm::ivec4{glm::round(glm::vec4{encoded, linear.w} * 255.0F)};
}

// Whether every pixel of the capture is within one step of the expected bytes, since the GPU's
// sRGB encoding may round differently from GLM's.
bool everyPixelIs(const real::render::FrameCapture& capture, glm::ivec4 expected) {
    for (std::size_t offset = 0; offset < capture.pixels.size(); offset += 4) {
        for (std::size_t channel = 0; channel < 4; ++channel) {
            const int actual = capture.pixels.at(offset + channel);
            if (std::abs(actual - expected[static_cast<glm::length_t>(channel)]) > 1) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

TEST_CASE("A frame capture holds the clear colour, encoded to sRGB", "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "frame capture test"});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // One channel in sRGB's linear segment, below 0.0031308, and two on its curve.
    const glm::vec4 clearColor{0.002F, 0.214F, 0.5F, 1.0F};
    const auto capture = renderer->captureFrame({.clearColor = clearColor});

    REQUIRE(capture.has_value());
    CHECK(capture->pixelSize == window->pixelSize());
    REQUIRE(capture->pixels.size() == static_cast<std::size_t>(capture->pixelSize.x) *
                                          static_cast<std::size_t>(capture->pixelSize.y) * 4);
    CHECK(everyPixelIs(*capture, expectedBytes(clearColor)));
}

TEST_CASE("A frame capture shows the frame it was asked for, not an earlier one", "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "frame capture test"});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Enough frames to fill every back buffer with the earlier colour.
    const glm::vec4 earlier{1.0F, 0.0F, 0.0F, 1.0F};
    for (int frame = 0; frame < 5; ++frame) {
        REQUIRE(renderer->renderFrame({.clearColor = earlier}).has_value());
    }
    const glm::vec4 requested{0.0F, 0.0F, 1.0F, 1.0F};
    const auto capture = renderer->captureFrame({.clearColor = requested});

    REQUIRE(capture.has_value());
    CHECK(everyPixelIs(*capture, expectedBytes(requested)));
}
