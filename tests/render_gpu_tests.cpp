#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"
#include "real/render/renderer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/common.hpp>
#include <glm/gtc/color_space.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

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

// The bytes of the pixel at a point given in clip space, as a vertex position would give it.
glm::ivec4 pixelAt(const real::render::FrameCapture& capture, glm::vec2 clipPosition) {
    // Clip-space y points up the window; the capture's rows run from the top down.
    const glm::vec2 fraction{(clipPosition.x + 1.0F) / 2.0F, (1.0F - clipPosition.y) / 2.0F};
    const glm::ivec2 pixel{glm::vec2{capture.pixelSize} * fraction};
    const std::size_t offset =
        ((static_cast<std::size_t>(pixel.y) * static_cast<std::size_t>(capture.pixelSize.x)) +
         static_cast<std::size_t>(pixel.x)) *
        4;
    return glm::ivec4{capture.pixels.at(offset), capture.pixels.at(offset + 1),
                      capture.pixels.at(offset + 2), capture.pixels.at(offset + 3)};
}

// Whether two pixels are within one step of each other in every channel.
bool closeTo(glm::ivec4 actual, glm::ivec4 expected) {
    const glm::ivec4 difference = glm::abs(actual - expected);
    return difference.x <= 1 && difference.y <= 1 && difference.z <= 1 && difference.w <= 1;
}

// A large triangle of one colour, its corners counterclockwise on the window: bottom left,
// bottom right, top.
real::render::Triangle counterclockwiseTriangle(glm::vec4 color) {
    return {.corners = {{{.position = {-0.8F, -0.8F, 0.0F}, .color = color},
                         {.position = {0.8F, -0.8F, 0.0F}, .color = color},
                         {.position = {0.0F, 0.8F, 0.0F}, .color = color}}}};
}

// Inside the triangle above, and well away from its edges.
constexpr glm::vec2 kTriangleCentroid{0.0F, -0.8F / 3.0F};
// Outside the triangle above: near the window's top left corner.
constexpr glm::vec2 kOutsideTriangle{-0.95F, 0.95F};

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

TEST_CASE("A triangle covers its pixels with its colour and leaves the rest cleared",
          "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "triangle test"});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const glm::vec4 clearColor{0.0F, 0.0F, 0.0F, 1.0F};
    const glm::vec4 triangleColor{0.214F, 0.5F, 0.0F, 1.0F};
    const std::vector triangles{counterclockwiseTriangle(triangleColor)};
    const auto capture = renderer->captureFrame({.clearColor = clearColor, .triangles = triangles});

    REQUIRE(capture.has_value());
    REQUIRE(capture->pixelSize == window->pixelSize());
    CHECK(closeTo(pixelAt(*capture, kTriangleCentroid), expectedBytes(triangleColor)));
    CHECK(closeTo(pixelAt(*capture, kOutsideTriangle), expectedBytes(clearColor)));
}

TEST_CASE("A triangle whose corners appear clockwise is not drawn", "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "triangle test"});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // The same triangle seen from behind: two corners swapped.
    real::render::Triangle clockwise = counterclockwiseTriangle({1.0F, 1.0F, 1.0F, 1.0F});
    std::swap(clockwise.corners.at(1), clockwise.corners.at(2));
    const std::vector triangles{clockwise};
    const glm::vec4 clearColor{0.0F, 0.0F, 1.0F, 1.0F};
    const auto capture = renderer->captureFrame({.clearColor = clearColor, .triangles = triangles});

    REQUIRE(capture.has_value());
    CHECK(everyPixelIs(*capture, expectedBytes(clearColor)));
}

TEST_CASE("Frames with more triangles than the renderer first made room for are drawn",
          "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "triangle test"});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // A small frame first, then ever larger ones, so that every frame slot's vertex buffer is
    // replaced by larger ones while earlier frames may still be in flight.
    const glm::vec4 color{1.0F, 0.0F, 0.0F, 1.0F};
    std::vector<real::render::Triangle> triangles;
    for (std::size_t count : {1U, 20U, 100U, 1000U}) {
        triangles.assign(count, counterclockwiseTriangle(color));
        for (int frame = 0; frame < 3; ++frame) {
            REQUIRE(renderer->renderFrame({.triangles = triangles}).has_value());
        }
    }
    // The last triangle changes colour, so that the capture shows it was drawn last, from this
    // frame's vertices rather than an earlier frame's.
    const glm::vec4 lastColor{0.0F, 1.0F, 0.0F, 1.0F};
    triangles.back() = counterclockwiseTriangle(lastColor);
    const auto capture = renderer->captureFrame({.triangles = triangles});

    REQUIRE(capture.has_value());
    CHECK(closeTo(pixelAt(*capture, kTriangleCentroid), expectedBytes(lastColor)));
}
