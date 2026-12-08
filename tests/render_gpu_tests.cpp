#include "real/asset/hdr_image.hpp"
#include "real/platform/platform.hpp"
#include "real/platform/window.hpp"
#include "real/render/renderer.hpp"
#include "real/render/shadow_fitting.hpp"
#include "real/tool_ui/context.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/common.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/quaternion_trigonometric.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/color_space.hpp>
#include <glm/gtc/epsilon.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#include "shading_reference.hpp"
#include <imgui.h>

// These tests present to a real, hidden window and need a GPU that meets the engine's
// baseline (docs/adr/0010-graphics-device-initialization.md), so they carry the gpu label that CI
// leaves out.

namespace {

namespace shading = real::tests::shading;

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

// The bytes of the pixel at a point given in NDC.
glm::ivec4 pixelAt(const real::render::FrameCapture& capture, glm::vec2 ndc) {
    // NDC y points up the window; the capture's rows run from the top down.
    const glm::vec2 fraction{(ndc.x + 1.0F) / 2.0F, (1.0F - ndc.y) / 2.0F};
    const glm::ivec2 pixel{glm::vec2{capture.pixelSize} * fraction};
    const std::size_t offset =
        ((static_cast<std::size_t>(pixel.y) * static_cast<std::size_t>(capture.pixelSize.x)) +
         static_cast<std::size_t>(pixel.x)) *
        4;
    return glm::ivec4{capture.pixels.at(offset), capture.pixels.at(offset + 1),
                      capture.pixels.at(offset + 2), capture.pixels.at(offset + 3)};
}

// The bytes of the pixel at a position given in window size units, from the window's top left.
glm::ivec4 pixelAtWindowPosition(const real::render::FrameCapture& capture,
                                 const real::platform::Window& window, glm::vec2 position) {
    const glm::vec2 pixelsPerUnit = glm::vec2{capture.pixelSize} / glm::vec2{window.windowSize()};
    const glm::ivec2 pixel{position * pixelsPerUnit};
    const std::size_t offset =
        ((static_cast<std::size_t>(pixel.y) * static_cast<std::size_t>(capture.pixelSize.x)) +
         static_cast<std::size_t>(pixel.x)) *
        4;
    return glm::ivec4{capture.pixels.at(offset), capture.pixels.at(offset + 1),
                      capture.pixels.at(offset + 2), capture.pixels.at(offset + 3)};
}

// Whether two pixels are within the given number of steps of each other in every channel.
bool within(glm::ivec4 actual, glm::ivec4 expected, int steps) {
    const glm::ivec4 difference = glm::abs(actual - expected);
    return difference.x <= steps && difference.y <= steps && difference.z <= steps &&
           difference.w <= steps;
}

// Whether two pixels are within one step of each other in every channel.
bool closeTo(glm::ivec4 actual, glm::ivec4 expected) {
    return within(actual, expected, 1);
}

// The EV100 whose exposure multiplier is 1: 1 / (1.2 × 2^EV100) = 1.
const float kUnitExposure = -std::log2(1.2F);

// A camera at the origin facing -Z whose vertical field of view is a right angle, so that the
// tangent of half of it is 1, and whose exposure lets all of the light through, so that the
// tests can check what the shader computes without scaling it.
real::render::Camera rightAngleCamera() {
    return {.verticalFieldOfView = std::numbers::pi_v<float> / 2.0F, .ev100 = kUnitExposure};
}

// Where a world-space point lands in NDC, seen by rightAngleCamera() on the captured window. This
// is worked out by hand rather than with the renderer's own matrices, so that the tests check the
// renderer against the conventions: a point at distance d in front of the camera is at NDC y = 1
// when it is d above the camera, and at NDC x = 1 when it is d times the aspect ratio to the right.
glm::vec2 ndcOf(glm::vec3 world, const real::render::FrameCapture& capture) {
    const float aspect =
        static_cast<float>(capture.pixelSize.x) / static_cast<float>(capture.pixelSize.y);
    const float distance = -world.z;
    return {world.x / (distance * aspect), world.y / distance};
}

glm::mat4 translation(glm::vec3 offset) {
    return glm::translate(glm::mat4{1.0F}, offset);
}

// A mesh made through REQUIRE, so that a test stops if it cannot be created.
real::render::Mesh makeMesh(real::render::Renderer& renderer,
                            std::span<const real::render::Vertex> vertices,
                            std::span<const std::uint32_t> indices) {
    auto mesh = renderer.createMesh(vertices, indices);
    REQUIRE(mesh.has_value());
    return std::move(*mesh);
}

// A corner facing +Z. The tests draw only base colours, so the normal and texture coordinate
// are there only because every vertex has them.
constexpr real::render::Vertex corner(glm::vec3 position) {
    return {.position = position, .normal = {0.0F, 0.0F, 1.0F}, .uv = {0.0F, 0.0F}};
}

// A large triangle in its local space, its corners counterclockwise seen from +Z: bottom left,
// bottom right, top.
constexpr std::array kTriangleCorners{corner({-0.8F, -0.8F, 0.0F}), corner({0.8F, -0.8F, 0.0F}),
                                      corner({0.0F, 0.8F, 0.0F})};
constexpr std::array<std::uint32_t, 3> kCounterclockwise{0, 1, 2};
// The same triangle seen from behind: two corners swapped.
constexpr std::array<std::uint32_t, 3> kClockwise{0, 2, 1};

real::render::Mesh counterclockwiseTriangle(real::render::Renderer& renderer) {
    return makeMesh(renderer, kTriangleCorners, kCounterclockwise);
}

// Where the triangle above is placed: one metre in front of rightAngleCamera().
const glm::vec3 kTriangleOffset{0.0F, 0.0F, -1.0F};
// In world space, inside the triangle above and well away from its edges.
constexpr glm::vec3 kTriangleCentroid{0.0F, -0.8F / 3.0F, -1.0F};

// A square 0.2 m across, centred on its local origin and facing +Z: four corners shared by two
// triangles through the indices.
real::render::Mesh smallSquare(real::render::Renderer& renderer) {
    const std::array corners{corner({-0.1F, -0.1F, 0.0F}), corner({0.1F, -0.1F, 0.0F}),
                             corner({0.1F, 0.1F, 0.0F}), corner({-0.1F, 0.1F, 0.0F})};
    constexpr std::array<std::uint32_t, 6> kIndices{0, 1, 2, 0, 2, 3};
    return makeMesh(renderer, corners, kIndices);
}

// The material the tests that are not about lighting draw with: a dielectric as rough as can be,
// with the given base colour and texture.
real::render::Material matte(glm::vec4 baseColor,
                             const real::render::Texture* baseColorTexture = nullptr) {
    return {.baseColor = baseColor,
            .baseColorTexture = baseColorTexture,
            .metallic = 0.0F,
            .roughness = 1.0F};
}

real::render::Drawable drawableOf(const real::render::Mesh& mesh, glm::vec4 baseColor,
                                  glm::mat4 transform) {
    return {.mesh = &mesh, .material = matte(baseColor), .transform = transform};
}

// What a matte() surface facing +Z shows in an unlitFrame() at a world-space point: its base
// colour, from the ambient light's diffuse, plus the little a rough dielectric reflects as
// specular. No glTF material reflects nothing, and that little grows from about 0.013 head-on
// towards grazing, so it is worked out for the way rightAngleCamera(), at the origin, sees the
// point. By default the point is straight ahead, seen head-on.
glm::vec4 unlit(glm::vec4 baseColor, glm::vec3 seenAt = {0.0F, 0.0F, -1.0F}) {
    const float nDotV = glm::dot(glm::vec3{0.0F, 0.0F, 1.0F}, glm::normalize(-seenAt));
    const glm::vec3 specular = shading::environmentBrdf(shading::kDielectricF0, 1.0F, nDotV);
    return {glm::vec3{baseColor} + specular, baseColor.w};
}

// A frame seen by rightAngleCamera() in which the light adds nothing, the ambient light is 1 nit
// from every direction and nothing is tone mapped, so that every matte() surface shows unlit()
// of its base colour, for the tests that are not about lighting.
real::render::FrameDesc unlitFrame(std::span<const real::render::Drawable> drawables,
                                   glm::vec4 clearColor = {0.0F, 0.0F, 0.0F, 1.0F}) {
    return {.clearColor = clearColor,
            .camera = rightAngleCamera(),
            .drawables = drawables,
            .light = {.direction = {0.0F, -1.0F, 0.0F}, .illuminance = 0.0F},
            .ambient = {.sky = {1.0F, 1.0F, 1.0F}, .ground = {1.0F, 1.0F, 1.0F}},
            .toneMapper = real::render::ToneMapper::None};
}

} // namespace

TEST_CASE("A frame capture holds the clear colour, encoded to sRGB but not tone mapped",
          "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "frame capture test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // One channel in sRGB's linear segment, below 0.0031308, and two on its curve. The default
    // tone mapper, PBR Neutral, would lower each of them.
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
    const auto window = platform->createWindow({.title = "frame capture test", .hidden = true});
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

TEST_CASE("Frames presented with vsync off look the same as with it on", "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "vsync test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const glm::vec4 clearColor{0.0F, 0.0F, 1.0F, 1.0F};
    const real::render::Mesh triangle = counterclockwiseTriangle(*renderer);
    const std::array drawables{
        drawableOf(triangle, {1.0F, 0.0F, 0.0F, 1.0F}, translation(kTriangleOffset))};
    const real::render::FrameDesc withVsync{
        .clearColor = clearColor, .camera = rightAngleCamera(), .drawables = drawables};
    real::render::FrameDesc withoutVsync = withVsync;
    withoutVsync.vsync = false;

    // Switching on any frame is allowed: enough frames without vsync to cycle every back buffer,
    // then one with it, then a capture without it.
    for (int frame = 0; frame < 5; ++frame) {
        REQUIRE(renderer->renderFrame(withoutVsync).has_value());
    }
    const auto captureWith = renderer->captureFrame(withVsync);
    const auto captureWithout = renderer->captureFrame(withoutVsync);

    REQUIRE(captureWith.has_value());
    REQUIRE(captureWithout.has_value());
    CHECK(captureWithout->pixelSize == captureWith->pixelSize);
    CHECK(captureWithout->pixels == captureWith->pixels);
}

TEST_CASE("Each frame's GPU time is reported once the GPU has finished it", "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "GPU time test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // No earlier frame exists, so none can have finished.
    const auto first = renderer->renderFrame({});
    REQUIRE(first.has_value());
    CHECK_FALSE(first->gpuTime.has_value());

    // Once every frame slot has been used, each call reuses one and reports its previous frame.
    // How long the GPU took depends on the machine, so only that it took some time is checked.
    for (int frame = 0; frame < 2; ++frame) {
        REQUIRE(renderer->renderFrame({}).has_value());
    }
    for (int frame = 0; frame < 3; ++frame) {
        const auto report = renderer->renderFrame({});
        REQUIRE(report.has_value());
        REQUIRE(report->gpuTime.has_value());
        CHECK(report->gpuTime.value_or(std::chrono::nanoseconds{0}) > std::chrono::nanoseconds{0});
    }
}

TEST_CASE("A mesh covers its pixels with its base colour and leaves the rest cleared",
          "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "mesh test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const glm::vec4 clearColor{0.0F, 0.0F, 0.0F, 1.0F};
    const glm::vec4 baseColor{0.214F, 0.5F, 0.0F, 1.0F};
    const real::render::Mesh triangle = counterclockwiseTriangle(*renderer);
    const std::array drawables{drawableOf(triangle, baseColor, translation(kTriangleOffset))};
    const auto capture = renderer->captureFrame(unlitFrame(drawables, clearColor));

    REQUIRE(capture.has_value());
    REQUIRE(capture->pixelSize == window->pixelSize());
    const float aspect =
        static_cast<float>(capture->pixelSize.x) / static_cast<float>(capture->pixelSize.y);
    // Near the window's top left corner, above the triangle's top.
    const glm::vec3 outsideTriangle{-0.95F * aspect, 0.95F, -1.0F};
    CHECK(closeTo(pixelAt(*capture, ndcOf(kTriangleCentroid, *capture)),
                  expectedBytes(unlit(baseColor, kTriangleCentroid))));
    CHECK(closeTo(pixelAt(*capture, ndcOf(outsideTriangle, *capture)), expectedBytes(clearColor)));
}

TEST_CASE("A triangle whose corners appear clockwise is not drawn", "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "mesh test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh clockwise = makeMesh(*renderer, kTriangleCorners, kClockwise);
    const std::array drawables{
        drawableOf(clockwise, {1.0F, 1.0F, 1.0F, 1.0F}, translation(kTriangleOffset))};
    const glm::vec4 clearColor{0.0F, 0.0F, 1.0F, 1.0F};
    const auto capture = renderer->captureFrame(
        {.clearColor = clearColor, .camera = rightAngleCamera(), .drawables = drawables});

    REQUIRE(capture.has_value());
    CHECK(everyPixelIs(*capture, expectedBytes(clearColor)));
}

TEST_CASE("A drawable appears where its transform and the camera put it", "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "camera test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Up and to the right, so that a flipped axis or a transposed matrix moves it elsewhere.
    const glm::vec3 centre{0.5F, 0.25F, -1.0F};
    const glm::vec4 clearColor{0.0F, 0.0F, 0.0F, 1.0F};
    const glm::vec4 squareColor{1.0F, 0.0F, 0.0F, 1.0F};
    const real::render::Mesh square = smallSquare(*renderer);
    const std::array drawables{drawableOf(square, squareColor, translation(centre))};
    const auto capture = renderer->captureFrame(unlitFrame(drawables, clearColor));

    REQUIRE(capture.has_value());
    // A point inside each of the square's two triangles, away from the diagonal they share, so
    // that both are drawn from the right indices.
    const glm::vec3 inLowerRight = centre + glm::vec3{0.05F, -0.05F, 0.0F};
    const glm::vec3 inUpperLeft = centre + glm::vec3{-0.05F, 0.05F, 0.0F};
    CHECK(closeTo(pixelAt(*capture, ndcOf(inLowerRight, *capture)),
                  expectedBytes(unlit(squareColor, inLowerRight))));
    CHECK(closeTo(pixelAt(*capture, ndcOf(inUpperLeft, *capture)),
                  expectedBytes(unlit(squareColor, inUpperLeft))));
    const glm::vec3 mirroredInX{-centre.x, centre.y, centre.z};
    const glm::vec3 mirroredInY{centre.x, -centre.y, centre.z};
    CHECK(closeTo(pixelAt(*capture, ndcOf(mirroredInX, *capture)), expectedBytes(clearColor)));
    CHECK(closeTo(pixelAt(*capture, ndcOf(mirroredInY, *capture)), expectedBytes(clearColor)));
}

TEST_CASE("Drawables sharing one mesh each draw it with their own transform and material",
          "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "mesh test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const glm::vec4 red{1.0F, 0.0F, 0.0F, 1.0F};
    const glm::vec4 green{0.0F, 1.0F, 0.0F, 1.0F};
    const real::render::Mesh square = smallSquare(*renderer);
    const glm::vec3 left{-0.5F, 0.0F, -1.0F};
    const glm::vec3 right{0.5F, 0.0F, -1.0F};
    // The drawable without a mesh between the two draws nothing and does not disturb the others.
    const std::array drawables{drawableOf(square, red, translation(left)),
                               real::render::Drawable{.mesh = nullptr},
                               drawableOf(square, green, translation(right))};
    const glm::vec4 clearColor{0.0F, 0.0F, 1.0F, 1.0F};
    const auto capture = renderer->captureFrame(unlitFrame(drawables, clearColor));

    REQUIRE(capture.has_value());
    CHECK(closeTo(pixelAt(*capture, ndcOf(left, *capture)), expectedBytes(unlit(red, left))));
    CHECK(closeTo(pixelAt(*capture, ndcOf(right, *capture)), expectedBytes(unlit(green, right))));
    CHECK(closeTo(pixelAt(*capture, ndcOf({0.0F, 0.0F, -1.0F}, *capture)),
                  expectedBytes(clearColor)));
}

TEST_CASE("A mesh destroyed right after a frame that drew it does not disturb later frames",
          "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "mesh lifetime test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const glm::vec4 red{1.0F, 0.0F, 0.0F, 1.0F};
    const glm::vec4 green{0.0F, 1.0F, 0.0F, 1.0F};

    // The triangle is destroyed while the GPU is most likely still drawing it: thousands of times
    // over, covering the window, which takes the GPU far longer than the CPU takes to get to the
    // next frames. In builds with assertions enabled, the debug layer fails an assertion if its
    // memory is freed before the GPU is done.
    {
        const real::render::Mesh triangle = counterclockwiseTriangle(*renderer);
        const std::vector drawables(4000, drawableOf(triangle, red,
                                                     glm::scale(translation(kTriangleOffset),
                                                                glm::vec3{4.0F, 4.0F, 1.0F})));
        REQUIRE(renderer->renderFrame(unlitFrame(drawables)).has_value());
    }
    for (int frame = 0; frame < 5; ++frame) {
        REQUIRE(renderer->renderFrame(unlitFrame({})).has_value());
    }

    // By now the first mesh's memory and descriptor have been handed back, and a new mesh may
    // reuse them: it must draw its own triangle.
    const real::render::Mesh square = smallSquare(*renderer);
    const std::array drawables{drawableOf(square, green, translation(kTriangleOffset))};
    const auto capture = renderer->captureFrame(unlitFrame(drawables));

    REQUIRE(capture.has_value());
    CHECK(
        closeTo(pixelAt(*capture, ndcOf(kTriangleOffset, *capture)), expectedBytes(unlit(green))));
    // Inside where the triangle was, outside the square.
    CHECK(closeTo(pixelAt(*capture, ndcOf(kTriangleCentroid, *capture)),
                  expectedBytes(glm::vec4{0.0F, 0.0F, 0.0F, 1.0F})));
}

TEST_CASE("A mesh still draws after it and its renderer have been moved", "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "mesh lifetime test", .hidden = true});
    REQUIRE(window.has_value());
    auto created = real::render::Renderer::create(*window);
    REQUIRE(created.has_value());
    // Declared before the meshes, so that it is destroyed after them, as it must be.
    std::optional<real::render::Renderer> renderer;

    real::render::Mesh first = counterclockwiseTriangle(*created);
    const real::render::Mesh triangle = std::move(first);
    renderer.emplace(std::move(*created));

    const glm::vec4 baseColor{1.0F, 0.0F, 0.0F, 1.0F};
    const std::array drawables{drawableOf(triangle, baseColor, translation(kTriangleOffset))};
    const auto capture = renderer->captureFrame(unlitFrame(drawables));

    REQUIRE(capture.has_value());
    CHECK(closeTo(pixelAt(*capture, ndcOf(kTriangleCentroid, *capture)),
                  expectedBytes(unlit(baseColor))));
}

TEST_CASE("The nearer of two overlapping drawables covers the overlap, whatever their order",
          "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "depth test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // A small square in front of a larger one, both centred straight ahead: the far one shows
    // only around the near one's edges.
    const glm::vec4 nearColor{1.0F, 0.0F, 0.0F, 1.0F};
    const glm::vec4 farColor{0.0F, 1.0F, 0.0F, 1.0F};
    const real::render::Mesh square = smallSquare(*renderer);
    const glm::vec3 nearCentre{0.0F, 0.0F, -1.0F};
    const glm::vec3 farCentre{0.0F, 0.0F, -2.0F};
    const real::render::Drawable nearDrawable =
        drawableOf(square, nearColor, translation(nearCentre));
    const real::render::Drawable farDrawable = drawableOf(
        square, farColor, glm::scale(translation(farCentre), glm::vec3{5.0F, 5.0F, 1.0F}));
    // Inside the far square (1 m across) but outside the near one (0.4 m across at the far
    // square's distance in this view).
    const glm::vec3 farOnly{0.3F, 0.0F, -2.0F};

    for (const bool nearFirst : {true, false}) {
        CAPTURE(nearFirst);
        const std::array drawables = nearFirst ? std::array{nearDrawable, farDrawable}
                                               : std::array{farDrawable, nearDrawable};
        const auto capture = renderer->captureFrame(unlitFrame(drawables));

        REQUIRE(capture.has_value());
        CHECK(closeTo(pixelAt(*capture, ndcOf(nearCentre, *capture)),
                      expectedBytes(unlit(nearColor, nearCentre))));
        CHECK(closeTo(pixelAt(*capture, ndcOf(farOnly, *capture)),
                      expectedBytes(unlit(farColor, farOnly))));
    }
}

TEST_CASE("Geometry behind the camera is not drawn", "[render][gpu]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "camera test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // The large triangle one metre behind the camera, once in each winding so that culling cannot
    // hide it: it would cover the middle of the window, mirrored, if points behind the camera were
    // not clipped.
    constexpr std::array<std::uint32_t, 6> kBothWindings{0, 1, 2, 0, 2, 1};
    const real::render::Mesh triangle = makeMesh(*renderer, kTriangleCorners, kBothWindings);
    const std::array drawables{
        drawableOf(triangle, {1.0F, 1.0F, 1.0F, 1.0F}, translation({0.0F, 0.0F, 1.0F}))};
    const glm::vec4 clearColor{0.0F, 0.0F, 1.0F, 1.0F};
    const auto capture = renderer->captureFrame(
        {.clearColor = clearColor, .camera = rightAngleCamera(), .drawables = drawables});

    REQUIRE(capture.has_value());
    CHECK(everyPixelIs(*capture, expectedBytes(clearColor)));
}

TEST_CASE("The tool UI is drawn over the scene with its sRGB colours as they are",
          "[render][gpu][tool_ui]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "tool UI test", .hidden = true});
    REQUIRE(window.has_value());
    auto ui = real::tool_ui::Context::create(*platform, *window);
    REQUIRE(ui.has_value());
    auto renderer = real::render::Renderer::create(*window, {.toolUi = true});
    REQUIRE(renderer.has_value());

    // A borderless ImGui window, 100 window size units square at the window's top left, filled
    // with one colour.
    const auto describeUi = [&ui] {
        ui->beginFrame();
        ImGui::SetNextWindowPos({0.0F, 0.0F});
        ImGui::SetNextWindowSize({100.0F, 100.0F});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0F);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0F);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4{0.2F, 0.4F, 0.6F, 1.0F});
        ImGui::Begin("filled", nullptr, ImGuiWindowFlags_NoDecoration);
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        return ui->endFrame();
    };
    // ImGui may hold a new window back for its first frame while it lays it out.
    REQUIRE(renderer->renderFrame({.ui = describeUi()}).has_value());

    const glm::vec4 clearColor{0.0F, 0.0F, 1.0F, 1.0F};
    const auto withUi = renderer->captureFrame({.clearColor = clearColor, .ui = describeUi()});
    const auto withoutUi = renderer->captureFrame({.clearColor = clearColor});

    REQUIRE(withUi.has_value());
    REQUIRE(withoutUi.has_value());
    const glm::vec2 inside{50.0F, 50.0F};
    // ImGui turns 0.2, 0.4 and 0.6 into bytes itself, as 51, 102 and 153. Encoding them to sRGB
    // a second time would make them brighter.
    CHECK(closeTo(pixelAtWindowPosition(*withUi, *window, inside), {51, 102, 153, 255}));
    CHECK(closeTo(pixelAtWindowPosition(*withoutUi, *window, inside), expectedBytes(clearColor)));
}

namespace {

// The lighting tests draw one small square, which faces +Z in its local space, in front of
// rightAngleCamera() and read the pixel at its centre, with nothing tone mapped, and check it
// against what the CPU reference of the shader computes (tests/shading_reference.hpp). Their
// colours and light strengths keep every result below 1, where the back buffer would clip it.
// Their ambient light has the same sky and ground, so it does not depend on the way the square
// faces. They turn shadows off, as the reference has none: a lit surface may shadow itself where
// the shadow map cannot hold its depth precisely enough (see "shadow acne" in CONTEXT.md).
const glm::vec4 kLitBaseColor{0.5F, 0.4F, 0.3F, 1.0F};
const glm::vec3 kLitAmbient{0.2F, 0.15F, 0.1F};
const glm::vec3 kLitLightColor{0.6F, 0.7F, 0.8F};
// In lux; with the base colour's 1/pi, a surface facing the light gets about half of its base
// colour from it.
constexpr float kLitIlluminance = 1.5F;

const real::render::AmbientLight kLitAmbientLight{.sky = kLitAmbient, .ground = kLitAmbient};

// The pixel at the centre of the small square, drawn with material, placed by transform, lit by
// light and ambient, and seen through camera.
glm::ivec4 litSquareCentre(real::render::Renderer& renderer, const real::render::Material& material,
                           glm::mat4 transform, const real::render::DirectionalLight& light,
                           const real::render::AmbientLight& ambient = kLitAmbientLight,
                           const real::render::Camera& camera = rightAngleCamera()) {
    const real::render::Mesh square = smallSquare(renderer);
    const std::array drawables{
        real::render::Drawable{.mesh = &square, .material = material, .transform = transform}};
    const auto capture = renderer.captureFrame({.camera = camera,
                                                .drawables = drawables,
                                                .light = light,
                                                .ambient = ambient,
                                                .shadows = {.enabled = false},
                                                .toneMapper = real::render::ToneMapper::None});
    REQUIRE(capture.has_value());
    return pixelAt(*capture, ndcOf(glm::vec3{transform[3]}, *capture));
}

// What the reference gives a surface with the material's factors, facing normal, at centre, seen
// from rightAngleCamera() at the origin, with an exposure multiplier of 1.
shading::Shading referenceAt(const real::render::Material& material, glm::vec3 normal,
                             glm::vec3 centre, const real::render::DirectionalLight& light,
                             const real::render::AmbientLight& ambient = kLitAmbientLight) {
    return shading::shade({.baseColor = glm::vec3{material.baseColor},
                           .metallic = material.metallic,
                           .roughness = material.roughness,
                           .normal = normal,
                           .towardsView = glm::normalize(-centre)},
                          light, ambient);
}

glm::ivec4 bytesOf(glm::vec3 linear) {
    return expectedBytes(glm::vec4{linear, 1.0F});
}

const glm::vec3 kFacingCamera{0.0F, 0.0F, 1.0F};

} // namespace

TEST_CASE("A surface facing the light gets the ambient light and all of the light's illuminance",
          "[render][gpu][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "lighting test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Travelling along -Z, straight into the square's face; its length does not matter.
    const real::render::DirectionalLight light{
        .direction = {0.0F, 0.0F, -3.0F}, .color = kLitLightColor, .illuminance = kLitIlluminance};

    const glm::vec3 centre{0.0F, 0.0F, -1.0F};
    const real::render::Material material = matte(kLitBaseColor);
    CHECK(closeTo(litSquareCentre(*renderer, material, translation(centre), light),
                  bytesOf(referenceAt(material, kFacingCamera, centre, light).total())));
}

TEST_CASE("A surface facing away from the light gets only the ambient light",
          "[render][gpu][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "lighting test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Travelling along +Z, so it reaches the square from behind.
    const real::render::DirectionalLight light{
        .direction = {0.0F, 0.0F, 1.0F}, .color = kLitLightColor, .illuminance = kLitIlluminance};

    const glm::vec3 centre{0.0F, 0.0F, -1.0F};
    const real::render::Material material = matte(kLitBaseColor);
    const shading::Shading reference = referenceAt(material, kFacingCamera, centre, light);
    REQUIRE(reference.directDiffuse + reference.directSpecular == glm::vec3{0.0F});
    CHECK(closeTo(litSquareCentre(*renderer, material, translation(centre), light),
                  bytesOf(reference.total())));
}

TEST_CASE("A surface at 60 degrees to the light is shaded as the reference says",
          "[render][gpu][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "lighting test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // 60 degrees from -Z, towards +X and down; cos 60 degrees is one half.
    const float angle = std::numbers::pi_v<float> / 3.0F;
    const real::render::DirectionalLight light{
        .direction = {std::sin(angle) * 0.6F, -std::sin(angle) * 0.8F, -std::cos(angle)},
        .color = kLitLightColor,
        .illuminance = kLitIlluminance};

    const glm::vec3 centre{0.0F, 0.0F, -1.0F};
    const real::render::Material material = matte(kLitBaseColor);
    CHECK(closeTo(litSquareCentre(*renderer, material, translation(centre), light),
                  bytesOf(referenceAt(material, kFacingCamera, centre, light).total())));
}

TEST_CASE("A turned and unevenly stretched surface is lit by the way it truly faces",
          "[render][gpu][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "lighting test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Turned 45 degrees about Y, then stretched twice as wide along world X. Transforming the
    // normal by this matrix itself would tilt it towards X, away from the square's true facing.
    const glm::mat4 transform =
        glm::scale(translation({0.0F, 0.0F, -1.5F}), glm::vec3{2.0F, 1.0F, 1.0F}) *
        glm::rotate(glm::mat4{1.0F}, std::numbers::pi_v<float> / 4.0F, glm::vec3{0.0F, 1.0F, 0.0F});
    // The square's true facing, worked out from its edges as the transform places them rather than
    // from the normal.
    const glm::vec3 across{transform * glm::vec4{1.0F, 0.0F, 0.0F, 0.0F}};
    const glm::vec3 up{transform * glm::vec4{0.0F, 1.0F, 0.0F, 0.0F}};
    const glm::vec3 facing = glm::normalize(glm::cross(across, up));
    const real::render::DirectionalLight light{
        .direction = -facing, .color = kLitLightColor, .illuminance = kLitIlluminance};

    const real::render::Material material = matte(kLitBaseColor);
    CHECK(closeTo(litSquareCentre(*renderer, material, transform, light),
                  bytesOf(referenceAt(material, facing, glm::vec3{transform[3]}, light).total())));
}

TEST_CASE("Each EV100 step up halves the light that reaches the back buffer",
          "[render][gpu][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "exposure test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Two steps up from an exposure multiplier of 1 lets a quarter of the light through, so four
    // times the light and ambient give what the unscaled formula gives.
    real::render::Camera stoppedDown = rightAngleCamera();
    stoppedDown.ev100 += 2.0F;
    const real::render::DirectionalLight light{.direction = {0.0F, 0.0F, -1.0F},
                                               .color = kLitLightColor,
                                               .illuminance = 4.0F * kLitIlluminance};
    const real::render::Mesh square = smallSquare(*renderer);
    const glm::vec3 centre{0.0F, 0.0F, -1.0F};
    const std::array drawables{drawableOf(square, kLitBaseColor, translation(centre))};
    const auto capture = renderer->captureFrame(
        {.camera = stoppedDown,
         .drawables = drawables,
         .light = light,
         .ambient = {.sky = 4.0F * kLitAmbient, .ground = 4.0F * kLitAmbient},
         .shadows = {.enabled = false},
         .toneMapper = real::render::ToneMapper::None});
    REQUIRE(capture.has_value());

    const real::render::DirectionalLight unscaled{
        .direction = light.direction, .color = kLitLightColor, .illuminance = kLitIlluminance};
    CHECK(closeTo(
        pixelAt(*capture, ndcOf(centre, *capture)),
        bytesOf(referenceAt(matte(kLitBaseColor), kFacingCamera, centre, unscaled).total())));
}

namespace {

// The hemisphere tests' ambient light: a sky and a ground different in every channel, so that
// mixing them up shows. Seen with kHemisphereEv100, every result stays below 1.
const real::render::AmbientLight kHemisphereAmbient{.sky = {1.2F, 1.4F, 1.6F},
                                                    .ground = {0.4F, 0.6F, 0.2F}};
// One step above the exposure multiplier of 1, so that half of the light gets through.
const float kHemisphereEv100 = kUnitExposure + 1.0F;

// The pixel at the centre of the small square, turned by facing and lit only by
// kHemisphereAmbient, with nothing tone mapped. The camera is turned the same way about the
// origin, so that it looks straight at the square's face, which stays in the middle of its view
// one metre away.
glm::ivec4 ambientLitSquareCentre(real::render::Renderer& renderer, glm::quat facing) {
    const real::render::Mesh square = smallSquare(renderer);
    const glm::vec3 centre = facing * glm::vec3{0.0F, 0.0F, -1.0F};
    const glm::mat4 transform = translation(centre) * glm::mat4_cast(facing);
    const std::array drawables{drawableOf(square, kLitBaseColor, transform)};
    real::render::Camera camera = rightAngleCamera();
    camera.orientation = facing;
    camera.ev100 = kHemisphereEv100;
    const auto capture =
        renderer.captureFrame({.camera = camera,
                               .drawables = drawables,
                               .light = {.direction = {0.0F, -1.0F, 0.0F}, .illuminance = 0.0F},
                               .ambient = kHemisphereAmbient,
                               .toneMapper = real::render::ToneMapper::None});
    REQUIRE(capture.has_value());
    return pixelAt(*capture, {0.0F, 0.0F});
}

// What the hemisphere tests expect of a square turned by facing and seen head-on: the base colour
// times the ambient luminance its normal sees, which the test passes so that it states it, plus
// the little a rough dielectric reflects of the luminance in its mirror direction, which is the
// same one; all times the camera's exposure.
glm::ivec4 ambientLit(glm::quat facing, glm::vec3 luminance) {
    const glm::vec3 normal = facing * glm::vec3{0.0F, 0.0F, 1.0F};
    const shading::Shading reference =
        shading::shade({.baseColor = glm::vec3{kLitBaseColor},
                        .metallic = 0.0F,
                        .roughness = 1.0F,
                        .normal = normal,
                        .towardsView = normal},
                       {.direction = {0.0F, -1.0F, 0.0F}, .illuminance = 0.0F}, kHemisphereAmbient);
    REQUIRE(glm::all(
        glm::epsilonEqual(reference.ambientDiffuse, glm::vec3{kLitBaseColor} * luminance, 1e-5F)));
    const real::render::Camera camera{.ev100 = kHemisphereEv100};
    return bytesOf(reference.total() * real::render::exposureMultiplier(camera));
}

// The small square faces +Z; turning it a right angle about X makes it face up or down.
constexpr glm::vec3 kXAxis{1.0F, 0.0F, 0.0F};
constexpr float kRightAngle = std::numbers::pi_v<float> / 2.0F;

} // namespace

TEST_CASE("A surface facing up gets the sky's ambient light", "[render][gpu][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "ambient light test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const glm::quat facingUp = glm::angleAxis(-kRightAngle, kXAxis);
    REQUIRE(glm::all(glm::epsilonEqual(facingUp * glm::vec3{0.0F, 0.0F, 1.0F},
                                       glm::vec3{0.0F, 1.0F, 0.0F}, 1e-6F)));

    CHECK(closeTo(ambientLitSquareCentre(*renderer, facingUp),
                  ambientLit(facingUp, kHemisphereAmbient.sky)));
}

TEST_CASE("A surface facing down gets the ground's ambient light", "[render][gpu][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "ambient light test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const glm::quat facingDown = glm::angleAxis(kRightAngle, kXAxis);
    REQUIRE(glm::all(glm::epsilonEqual(facingDown * glm::vec3{0.0F, 0.0F, 1.0F},
                                       glm::vec3{0.0F, -1.0F, 0.0F}, 1e-6F)));

    CHECK(closeTo(ambientLitSquareCentre(*renderer, facingDown),
                  ambientLit(facingDown, kHemisphereAmbient.ground)));
}

TEST_CASE("A surface facing sideways gets the average of the sky's and the ground's ambient light",
          "[render][gpu][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "ambient light test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Unturned, the square faces +Z, level with the horizon.
    const glm::quat facingSideways{1.0F, 0.0F, 0.0F, 0.0F};

    CHECK(closeTo(
        ambientLitSquareCentre(*renderer, facingSideways),
        ambientLit(facingSideways, (kHemisphereAmbient.sky + kHemisphereAmbient.ground) / 2.0F)));
}

namespace {

// Khronos PBR Neutral as its reference implementation computes it, on the CPU, to check the
// shader's against: https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral
glm::vec3 pbrNeutral(glm::vec3 color) {
    constexpr float kStartCompression = 0.8F - 0.04F;
    constexpr float kDesaturation = 0.15F;
    const float x = glm::min(color.x, glm::min(color.y, color.z));
    const float offset = x < 0.08F ? x - (6.25F * x * x) : 0.04F;
    color -= offset;
    const float peak = glm::max(color.x, glm::max(color.y, color.z));
    if (peak < kStartCompression) {
        return color;
    }
    constexpr float kD = 1.0F - kStartCompression;
    const float newPeak = 1.0F - (kD * kD / (peak + kD - kStartCompression));
    color *= newPeak / peak;
    const float g = 1.0F - (1.0F / ((kDesaturation * (peak - newPeak)) + 1.0F));
    return glm::mix(color, glm::vec3{newPeak}, g);
}

// The pixel at the centre of a small square lit only by an ambient light of 1 nit and seen
// with an exposure multiplier of 1, so that the high dynamic range target holds exactly the given
// colour, then tone mapped with the given tone mapper. The square is a metal as rough as can be,
// whose only light is the specular it reflects of the ambient light: base colour × A + B, with A
// and B from the environment BRDF. Its base colour is worked back from the colour wanted, which
// keeps it positive even for black.
glm::ivec4 toneMappedSquareCentre(real::render::Renderer& renderer, glm::vec4 hdrColor,
                                  real::render::ToneMapper toneMapper) {
    const glm::vec3 b = shading::environmentBrdf(glm::vec3{0.0F}, 1.0F, 1.0F);
    const glm::vec3 a = shading::environmentBrdf(glm::vec3{1.0F}, 1.0F, 1.0F) - b;
    const glm::vec4 baseColor{(glm::vec3{hdrColor} - b) / a, hdrColor.w};
    const real::render::Mesh square = smallSquare(renderer);
    const glm::vec3 centre{0.0F, 0.0F, -1.0F};
    const std::array drawables{real::render::Drawable{
        .mesh = &square,
        .material = {.baseColor = baseColor, .metallic = 1.0F, .roughness = 1.0F},
        .transform = translation(centre)}};
    real::render::FrameDesc frame = unlitFrame(drawables);
    frame.toneMapper = toneMapper;
    const auto capture = renderer.captureFrame(frame);
    REQUIRE(capture.has_value());
    return pixelAt(*capture, ndcOf(centre, *capture));
}

} // namespace

TEST_CASE("PBR Neutral leaves a mid-grey below its compression threshold as the reference does",
          "[render][gpu][tone_mapping]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "tone mapping test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Below the threshold PBR Neutral only takes away the 4% a dielectric's specular reflection
    // adds to a lit surface, so 0.18 grey with that 4% on top comes out as 0.18 grey: unchanged
    // in hue, saturation and brightness.
    const glm::vec4 midGreyWithSpecular{0.22F, 0.22F, 0.22F, 1.0F};
    const glm::vec3 reference = pbrNeutral(glm::vec3{midGreyWithSpecular});
    REQUIRE(glm::all(glm::lessThan(glm::abs(reference - glm::vec3{0.18F}), glm::vec3{1e-6F})));

    CHECK(closeTo(toneMappedSquareCentre(*renderer, midGreyWithSpecular,
                                         real::render::ToneMapper::PbrNeutral),
                  expectedBytes(glm::vec4{0.18F, 0.18F, 0.18F, 1.0F})));
}

TEST_CASE("PBR Neutral keeps a very bright colour below 1 as the reference does",
          "[render][gpu][tone_mapping]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "tone mapping test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Four times brighter than the display's white, and tinted, so that the desaturation of the
    // highlights shows. Much brighter inputs come so close to 1 that 8 bits cannot tell them
    // from it.
    const glm::vec4 bright{4.0F, 3.0F, 2.0F, 1.0F};
    const glm::vec3 reference = pbrNeutral(glm::vec3{bright});
    REQUIRE(glm::all(glm::lessThan(reference, glm::vec3{1.0F})));

    const glm::ivec4 pixel =
        toneMappedSquareCentre(*renderer, bright, real::render::ToneMapper::PbrNeutral);
    CHECK(closeTo(pixel, expectedBytes(glm::vec4{reference, 1.0F})));
    CHECK(pixel.x < 255);
    CHECK(pixel.y < 255);
    CHECK(pixel.z < 255);
}

TEST_CASE("Without tone mapping a colour brighter than 1 is clipped",
          "[render][gpu][tone_mapping]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "tone mapping test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    CHECK(closeTo(
        toneMappedSquareCentre(*renderer, {4.0F, 0.5F, 2.0F, 1.0F}, real::render::ToneMapper::None),
        expectedBytes(glm::vec4{1.0F, 0.5F, 1.0F, 1.0F})));
}

TEST_CASE("AgX keeps a very bright colour below 1 and black black", "[render][gpu][tone_mapping]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "tone mapping test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const glm::ivec4 bright =
        toneMappedSquareCentre(*renderer, {4.0F, 3.0F, 2.0F, 1.0F}, real::render::ToneMapper::AgX);
    CHECK(bright.x < 255);
    CHECK(bright.y < 255);
    CHECK(bright.z < 255);
    // Brighter channels stay brighter.
    CHECK(bright.x > bright.y);
    CHECK(bright.y > bright.z);

    const glm::ivec4 black =
        toneMappedSquareCentre(*renderer, {0.0F, 0.0F, 0.0F, 1.0F}, real::render::ToneMapper::AgX);
    CHECK(within(black, {0, 0, 0, 255}, 2));
}

namespace {

// One texel's bytes as TextureDesc takes them: red, green, blue, alpha, encoded as the texture
// says.
using Texel = std::array<std::uint8_t, 4>;

// A texture made through REQUIRE from its mip levels, largest first, each one's texels row by row
// from the top.
real::render::Texture
makeTexture(real::render::Renderer& renderer, glm::ivec2 size,
            std::span<const std::vector<Texel>> levels,
            real::render::ColorEncoding encoding = real::render::ColorEncoding::Srgb) {
    std::vector<std::vector<std::byte>> bytes;
    bytes.reserve(levels.size());
    for (const std::vector<Texel>& level : levels) {
        const std::span<const std::byte> levelBytes = std::as_bytes(std::span{level});
        bytes.emplace_back(levelBytes.begin(), levelBytes.end());
    }
    const std::vector<std::span<const std::byte>> mips(bytes.begin(), bytes.end());
    auto texture = renderer.createTexture({.size = size, .mips = mips, .encoding = encoding});
    REQUIRE(texture.has_value());
    return std::move(*texture);
}

// A 1x1 texture: wherever it is sampled, it gives its one texel.
real::render::Texture
plainTexture(real::render::Renderer& renderer, Texel texel,
             real::render::ColorEncoding encoding = real::render::ColorEncoding::Srgb) {
    const std::array levels{std::vector{texel}};
    return makeTexture(renderer, {1, 1}, levels, encoding);
}

// The linear colour the sampler decodes a texel to. GLM's decoding stands in for the GPU's.
glm::vec4 decoded(Texel texel) {
    const glm::vec4 encoded =
        glm::vec4{texel.at(0), texel.at(1), texel.at(2), texel.at(3)} / 255.0F;
    return {glm::convertSRGBToLinear(glm::vec3{encoded}), encoded.w};
}

} // namespace

TEST_CASE("A texture's top left texel is at texture coordinate (0, 0)", "[render][gpu][texture]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "texture test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    constexpr Texel kRed{255, 0, 0, 255};
    constexpr Texel kGreen{0, 255, 0, 255};
    constexpr Texel kBlue{0, 0, 255, 255};
    constexpr Texel kWhite{255, 255, 255, 255};
    // Top row red, green; bottom row blue, white; then the 1x1 level, which is not sampled here.
    const std::array levels{std::vector{kRed, kGreen, kBlue, kWhite},
                            std::vector{Texel{128, 128, 128, 255}}};
    const real::render::Texture texture = makeTexture(*renderer, {2, 2}, levels);

    // A square one metre across facing the camera, with the texture's top left on its top left
    // corner, as the sandbox's squares have it.
    const std::array corners{
        real::render::Vertex{
            .position = {-0.5F, -0.5F, 0.0F}, .normal = {0.0F, 0.0F, 1.0F}, .uv = {0.0F, 1.0F}},
        real::render::Vertex{
            .position = {0.5F, -0.5F, 0.0F}, .normal = {0.0F, 0.0F, 1.0F}, .uv = {1.0F, 1.0F}},
        real::render::Vertex{
            .position = {0.5F, 0.5F, 0.0F}, .normal = {0.0F, 0.0F, 1.0F}, .uv = {1.0F, 0.0F}},
        real::render::Vertex{
            .position = {-0.5F, 0.5F, 0.0F}, .normal = {0.0F, 0.0F, 1.0F}, .uv = {0.0F, 0.0F}}};
    constexpr std::array<std::uint32_t, 6> kIndices{0, 1, 2, 0, 2, 3};
    const real::render::Mesh square = makeMesh(*renderer, corners, kIndices);
    const std::array drawables{real::render::Drawable{.mesh = &square,
                                                      .material = matte(glm::vec4{1.0F}, &texture),
                                                      .transform = translation(kTriangleOffset)}};
    const auto capture = renderer->captureFrame(unlitFrame(drawables));
    REQUIRE(capture.has_value());

    // Each quadrant's centre is a texel's centre, but the pixel there is up to half a pixel off
    // it. GPUs work out filter weights in fixed point, typically in 256ths, so a neighbouring
    // texel still gets a weight of one or two 256ths, and the sRGB encoding turns that into about
    // 20 steps in a channel that should be zero. A texel in the wrong place is off by over 200.
    constexpr int kSteps = 32;
    const auto quadrant = [&capture](glm::vec2 offset) {
        return pixelAt(*capture, ndcOf(kTriangleOffset + glm::vec3{offset, 0.0F}, *capture));
    };
    CHECK(within(quadrant({-0.25F, 0.25F}), expectedBytes(unlit(decoded(kRed))), kSteps));
    CHECK(within(quadrant({0.25F, 0.25F}), expectedBytes(unlit(decoded(kGreen))), kSteps));
    CHECK(within(quadrant({-0.25F, -0.25F}), expectedBytes(unlit(decoded(kBlue))), kSteps));
    CHECK(within(quadrant({0.25F, -0.25F}), expectedBytes(unlit(decoded(kWhite))), kSteps));
}

TEST_CASE("A material without a texture shows its plain base colour beside a textured one",
          "[render][gpu][texture]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "texture test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Texture texture = plainTexture(*renderer, {40, 200, 90, 255});
    const real::render::Mesh square = smallSquare(*renderer);
    const glm::vec4 baseColor{0.6F, 0.2F, 0.9F, 1.0F};
    const glm::vec3 left{-0.3F, 0.0F, -1.0F};
    const glm::vec3 right{0.3F, 0.0F, -1.0F};
    // The textured one first, so the plain one is drawn after a texture was in use.
    const std::array drawables{real::render::Drawable{.mesh = &square,
                                                      .material = matte(glm::vec4{1.0F}, &texture),
                                                      .transform = translation(left)},
                               drawableOf(square, baseColor, translation(right))};
    const auto capture = renderer->captureFrame(unlitFrame(drawables));

    REQUIRE(capture.has_value());
    CHECK(closeTo(pixelAt(*capture, ndcOf(left, *capture)),
                  expectedBytes(unlit(decoded({40, 200, 90, 255})))));
    CHECK(closeTo(pixelAt(*capture, ndcOf(right, *capture)), expectedBytes(unlit(baseColor))));
}

TEST_CASE("A texture multiplies its material's base colour", "[render][gpu][texture]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "texture test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    constexpr Texel kTexel{188, 128, 255, 255};
    const real::render::Texture texture = plainTexture(*renderer, kTexel);
    const real::render::Mesh square = smallSquare(*renderer);
    const glm::vec4 baseColor{0.5F, 1.0F, 0.25F, 1.0F};
    const std::array drawables{real::render::Drawable{.mesh = &square,
                                                      .material = matte(baseColor, &texture),
                                                      .transform = translation(kTriangleOffset)}};
    const auto capture = renderer->captureFrame(unlitFrame(drawables));

    REQUIRE(capture.has_value());
    CHECK(closeTo(pixelAt(*capture, ndcOf(kTriangleOffset, *capture)),
                  expectedBytes(unlit(baseColor * decoded(kTexel)))));
}

TEST_CASE("A texel's sRGB value is decoded to linear before it is shaded",
          "[render][gpu][texture]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "texture test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Red in sRGB's linear segment, below 0.04045 encoded, and the others on its curve.
    constexpr Texel kTexel{10, 60, 200, 255};
    const real::render::Texture texture = plainTexture(*renderer, kTexel);
    const real::render::Mesh square = smallSquare(*renderer);
    const std::array drawables{real::render::Drawable{.mesh = &square,
                                                      .material = matte(glm::vec4{1.0F}, &texture),
                                                      .transform = translation(kTriangleOffset)}};
    const auto capture = renderer->captureFrame(unlitFrame(drawables));

    REQUIRE(capture.has_value());
    CHECK(closeTo(pixelAt(*capture, ndcOf(kTriangleOffset, *capture)),
                  expectedBytes(unlit(decoded(kTexel)))));
}

TEST_CASE("A texture destroyed right after a frame that drew with it does not disturb later frames",
          "[render][gpu][texture]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "texture lifetime test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh triangle = counterclockwiseTriangle(*renderer);
    const real::render::Mesh square = smallSquare(*renderer);

    // As in the mesh lifetime test, the GPU is most likely still drawing with the texture when it
    // is destroyed, and the debug layer fails an assertion if its memory is freed too soon.
    {
        const real::render::Texture red = plainTexture(*renderer, {255, 0, 0, 255});
        const real::render::Drawable drawable{
            .mesh = &triangle,
            .material = matte(glm::vec4{1.0F}, &red),
            .transform = glm::scale(translation(kTriangleOffset), glm::vec3{4.0F, 4.0F, 1.0F})};
        const std::vector drawables(4000, drawable);
        REQUIRE(renderer->renderFrame(unlitFrame(drawables)).has_value());
    }
    for (int frame = 0; frame < 5; ++frame) {
        REQUIRE(renderer->renderFrame(unlitFrame({})).has_value());
    }

    // A new texture may reuse the first one's descriptor: it must show its own texel.
    constexpr Texel kGreen{0, 255, 0, 255};
    const real::render::Texture green = plainTexture(*renderer, kGreen);
    const std::array drawables{real::render::Drawable{.mesh = &square,
                                                      .material = matte(glm::vec4{1.0F}, &green),
                                                      .transform = translation(kTriangleOffset)}};
    const auto capture = renderer->captureFrame(unlitFrame(drawables));

    REQUIRE(capture.has_value());
    CHECK(closeTo(pixelAt(*capture, ndcOf(kTriangleOffset, *capture)),
                  expectedBytes(unlit(decoded(kGreen)))));
}

namespace {

// The metallic-roughness tests' light: head-on, from behind the camera, bright enough that a
// rough highlight shows clearly, with no ambient light, so that only the direct BRDF is seen.
const real::render::DirectionalLight kHeadOnLight{
    .direction = {0.0F, 0.0F, -1.0F}, .color = {1.0F, 1.0F, 1.0F}, .illuminance = 1.5F};
const real::render::AmbientLight kNoAmbient{.sky = {0.0F, 0.0F, 0.0F},
                                            .ground = {0.0F, 0.0F, 0.0F}};
const glm::vec3 kSquareCentre{0.0F, 0.0F, -1.0F};

} // namespace

TEST_CASE("A rough dielectric facing the light shows its diffuse and specular as the formula gives",
          "[render][gpu][lighting][metallic_roughness]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window =
        platform->createWindow({.title = "metallic-roughness test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Material material{
        .baseColor = kLitBaseColor, .metallic = 0.0F, .roughness = 0.6F};
    const shading::Shading reference =
        referenceAt(material, kFacingCamera, kSquareCentre, kHeadOnLight, kNoAmbient);
    // Both parts are there, and the highlight is large enough to tell apart from diffuse alone.
    REQUIRE(glm::all(glm::greaterThan(reference.directDiffuse, glm::vec3{0.1F})));
    REQUIRE(glm::all(glm::greaterThan(reference.directSpecular, glm::vec3{0.02F})));

    const glm::ivec4 pixel =
        litSquareCentre(*renderer, material, translation(kSquareCentre), kHeadOnLight, kNoAmbient);

    CHECK(closeTo(pixel, bytesOf(reference.directDiffuse + reference.directSpecular)));
    CHECK_FALSE(within(pixel, bytesOf(reference.directDiffuse), 3));
}

TEST_CASE("A metal has no diffuse light, only specular in its base colour",
          "[render][gpu][lighting][metallic_roughness]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window =
        platform->createWindow({.title = "metallic-roughness test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Material metal{
        .baseColor = {0.9F, 0.6F, 0.3F, 1.0F}, .metallic = 1.0F, .roughness = 0.6F};
    const shading::Shading reference =
        referenceAt(metal, kFacingCamera, kSquareCentre, kHeadOnLight, kNoAmbient);
    REQUIRE(reference.directDiffuse == glm::vec3{0.0F});

    const glm::ivec4 pixel =
        litSquareCentre(*renderer, metal, translation(kSquareCentre), kHeadOnLight, kNoAmbient);
    CHECK(closeTo(pixel, bytesOf(reference.directSpecular)));

    // A dielectric of the same colour would add its diffuse, far brighter than the 4 % it
    // reflects head-on.
    real::render::Material dielectric = metal;
    dielectric.metallic = 0.0F;
    const shading::Shading asDielectric =
        referenceAt(dielectric, kFacingCamera, kSquareCentre, kHeadOnLight, kNoAmbient);
    CHECK_FALSE(
        within(pixel, bytesOf(asDielectric.directDiffuse + asDielectric.directSpecular), 3));
}

TEST_CASE("A metallic-roughness texture multiplies roughness by its green and metallic by its blue",
          "[render][gpu][lighting][metallic_roughness]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window =
        platform->createWindow({.title = "metallic-roughness test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Linear numbers: green 153 is roughness 0.6 and blue 64 metallic about 0.25. Red and alpha
    // are not glTF's, so they are set to what would show if they were read.
    constexpr Texel kTexel{255, 153, 64, 0};
    const real::render::Texture texture =
        plainTexture(*renderer, kTexel, real::render::ColorEncoding::Linear);
    const real::render::Material textured{.baseColor = kLitBaseColor,
                                          .metallic = 1.0F,
                                          .roughness = 1.0F,
                                          .metallicRoughnessTexture = &texture};
    // What the factors become once the texture has multiplied them. Read through an sRGB view,
    // green would decode to about 0.32 and blue to about 0.05, much darker numbers.
    const real::render::Material expected{
        .baseColor = kLitBaseColor, .metallic = 64.0F / 255.0F, .roughness = 153.0F / 255.0F};

    const glm::ivec4 pixel =
        litSquareCentre(*renderer, textured, translation(kSquareCentre), kHeadOnLight, kNoAmbient);

    CHECK(closeTo(
        pixel, bytesOf(referenceAt(expected, kFacingCamera, kSquareCentre, kHeadOnLight, kNoAmbient)
                           .total())));
}

namespace {

// What the reference gives the small square at kSquareCentre, facing the camera, with the
// material's factors, the given part of the ambient light reaching it, and the given emissive
// luminance after its texture.
shading::Shading referenceWith(const real::render::Material& material, float occlusion,
                               glm::vec3 emissive, const real::render::DirectionalLight& light,
                               const real::render::AmbientLight& ambient) {
    return shading::shade({.baseColor = glm::vec3{material.baseColor},
                           .metallic = material.metallic,
                           .roughness = material.roughness,
                           .normal = kFacingCamera,
                           .towardsView = glm::normalize(-kSquareCentre),
                           .occlusion = occlusion,
                           .emissive = emissive},
                          light, ambient);
}

const real::render::DirectionalLight kLightOff{.direction = {0.0F, 0.0F, -1.0F},
                                               .illuminance = 0.0F};

} // namespace

TEST_CASE("An emissive surface with the lights off shows its luminance times the exposure",
          "[render][gpu][lighting][emissive]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "emissive test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // One EV100 step above the unit exposure lets half of the light through, so that the result
    // shows that the emission is exposed like any other light.
    real::render::Camera camera = rightAngleCamera();
    camera.ev100 += 1.0F;
    const glm::vec3 emissive{1.2F, 0.8F, 0.4F};
    real::render::Material material = matte(kLitBaseColor);
    material.emissive = emissive;

    const glm::ivec4 pixel = litSquareCentre(*renderer, material, translation(kSquareCentre),
                                             kLightOff, kNoAmbient, camera);

    REQUIRE(real::render::exposureMultiplier(camera) == Catch::Approx(0.5F));
    CHECK(closeTo(pixel, bytesOf(emissive * real::render::exposureMultiplier(camera))));
}

TEST_CASE("An emissive texture multiplies the emissive luminance by its decoded colour",
          "[render][gpu][lighting][emissive][texture]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "emissive test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    constexpr Texel kOrange{255, 128, 64, 255};
    const real::render::Texture texture = plainTexture(*renderer, kOrange);
    const glm::vec3 emissive{0.9F, 0.9F, 0.9F};
    real::render::Material material = matte(kLitBaseColor);
    material.emissive = emissive;
    material.emissiveTexture = &texture;

    const glm::ivec4 pixel =
        litSquareCentre(*renderer, material, translation(kSquareCentre), kLightOff, kNoAmbient);

    // Read as linear numbers, green and blue would be about 0.5 and 0.25 rather than 0.22 and 0.05.
    CHECK(closeTo(pixel, bytesOf(emissive * glm::vec3{decoded(kOrange)})));
}

TEST_CASE("An occlusion of 0 removes the ambient light but leaves the directional light",
          "[render][gpu][lighting][occlusion]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "occlusion test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Occlusion is read from red alone; the other channels are set to what would show if they
    // were read.
    constexpr Texel kFullyOccluded{0, 255, 255, 255};
    const real::render::Texture texture =
        plainTexture(*renderer, kFullyOccluded, real::render::ColorEncoding::Linear);
    real::render::Material material = matte(kLitBaseColor);
    material.occlusionTexture = &texture;
    const real::render::DirectionalLight light{
        .direction = {0.0F, 0.0F, -1.0F}, .color = kLitLightColor, .illuminance = kLitIlluminance};

    const shading::Shading occluded =
        referenceWith(material, 0.0F, glm::vec3{0.0F}, light, kLitAmbientLight);
    const shading::Shading open =
        referenceWith(material, 1.0F, glm::vec3{0.0F}, light, kLitAmbientLight);
    REQUIRE(occluded.ambientDiffuse + occluded.ambientSpecular == glm::vec3{0.0F});
    REQUIRE(glm::all(glm::greaterThan(occluded.directDiffuse, glm::vec3{0.1F})));

    const glm::ivec4 pixel =
        litSquareCentre(*renderer, material, translation(kSquareCentre), light, kLitAmbientLight);

    CHECK(closeTo(pixel, bytesOf(occluded.total())));
    CHECK_FALSE(within(pixel, bytesOf(open.total()), 3));
}

TEST_CASE("Occlusion strength blends between no occlusion and the occlusion texture's",
          "[render][gpu][lighting][occlusion]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "occlusion test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    constexpr Texel kFullyOccluded{0, 0, 0, 255};
    const real::render::Texture texture =
        plainTexture(*renderer, kFullyOccluded, real::render::ColorEncoding::Linear);
    const float strength = GENERATE(0.0F, 0.25F, 1.0F);
    real::render::Material material = matte(kLitBaseColor);
    material.occlusionTexture = &texture;
    material.occlusionStrength = strength;
    // Only ambient light, bright enough that a quarter of it is several steps.
    const real::render::AmbientLight ambient{.sky = {0.6F, 0.5F, 0.4F},
                                             .ground = {0.6F, 0.5F, 0.4F}};

    const glm::ivec4 pixel =
        litSquareCentre(*renderer, material, translation(kSquareCentre), kLightOff, ambient);

    // mix(1, 0, strength) of the ambient light reaches the surface.
    CAPTURE(strength);
    CHECK(closeTo(
        pixel, bytesOf(referenceWith(material, 1.0F - strength, glm::vec3{0.0F}, kLightOff, ambient)
                           .total())));
}

namespace {

// The normal mapping tests' light: from the upper right in front of the square, so that a normal
// leaning right or up gets more of it, and one leaning left or down less.
const real::render::DirectionalLight kSlantedLight{
    .direction = {-0.5F, -0.5F, -0.7F}, .color = kLitLightColor, .illuminance = kLitIlluminance};

// A normal texel leaning right (red) and up (green) in tangent space, about 24 and 17 degrees.
constexpr Texel kTiltedNormal{179, 166, 238, 255};
// What a normal texture holds where the surface faces along the mesh's normal.
constexpr Texel kFlatNormal{128, 128, 255, 255};

// The small square, its corners given the tangent, counterclockwise seen from +Z, or clockwise for
// a mirroring transform to turn counterclockwise.
real::render::Mesh tangentSquare(real::render::Renderer& renderer, glm::vec4 tangent,
                                 bool clockwise = false) {
    std::array corners{corner({-0.1F, -0.1F, 0.0F}), corner({0.1F, -0.1F, 0.0F}),
                       corner({0.1F, 0.1F, 0.0F}), corner({-0.1F, 0.1F, 0.0F})};
    for (real::render::Vertex& vertex : corners) {
        vertex.tangent = tangent;
    }
    constexpr std::array<std::uint32_t, 6> kCounterclockwiseSquare{0, 1, 2, 0, 2, 3};
    constexpr std::array<std::uint32_t, 6> kClockwiseSquare{0, 2, 1, 0, 3, 2};
    return makeMesh(renderer, corners, clockwise ? kClockwiseSquare : kCounterclockwiseSquare);
}

// The pixel at the centre of the mesh, drawn with the material where the transform puts it, lit
// by kSlantedLight and kLitAmbientLight, with shadows off as in the lighting tests.
glm::ivec4 slantlyLitCentre(real::render::Renderer& renderer, const real::render::Mesh& mesh,
                            const real::render::Material& material, glm::mat4 transform) {
    const std::array drawables{
        real::render::Drawable{.mesh = &mesh, .material = material, .transform = transform}};
    const auto capture = renderer.captureFrame({.camera = rightAngleCamera(),
                                                .drawables = drawables,
                                                .light = kSlantedLight,
                                                .ambient = kLitAmbientLight,
                                                .shadows = {.enabled = false},
                                                .toneMapper = real::render::ToneMapper::None});
    REQUIRE(capture.has_value());
    return pixelAt(*capture, ndcOf(glm::vec3{transform[3]}, *capture));
}

// The world-space normal a normal texel gives a surface whose tangent, bitangent and normal are
// the given world-space axes, worked out as FrameDesc's comment says.
glm::vec3 mappedNormal(Texel texel, float scale, glm::vec3 tangent, glm::vec3 bitangent,
                       glm::vec3 normal) {
    glm::vec3 tangentSpace =
        (glm::vec3{texel.at(0), texel.at(1), texel.at(2)} / 255.0F * 2.0F) - 1.0F;
    tangentSpace.x *= scale;
    tangentSpace.y *= scale;
    return glm::normalize((tangentSpace.x * tangent) + (tangentSpace.y * bitangent) +
                          (tangentSpace.z * normal));
}

const glm::vec3 kRight{1.0F, 0.0F, 0.0F};
const glm::vec3 kUp{0.0F, 1.0F, 0.0F};

} // namespace

TEST_CASE("A flat normal texture shades exactly like no normal texture",
          "[render][gpu][lighting][normal_map]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "normal map test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Texture flat =
        plainTexture(*renderer, kFlatNormal, real::render::ColorEncoding::Linear);
    const real::render::Mesh square = tangentSquare(*renderer, {1.0F, 0.0F, 0.0F, 1.0F});
    const real::render::Material plain = matte(kLitBaseColor);
    real::render::Material mapped = plain;
    mapped.normalTexture = &flat;

    const glm::ivec4 withoutTexture =
        slantlyLitCentre(*renderer, square, plain, translation(kSquareCentre));
    const glm::ivec4 withTexture =
        slantlyLitCentre(*renderer, square, mapped, translation(kSquareCentre));

    CHECK(withTexture == withoutTexture);
    // And both are lit as the square's own normal would be.
    CHECK(
        closeTo(withoutTexture,
                bytesOf(referenceAt(plain, kFacingCamera, kSquareCentre, kSlantedLight).total())));
}

TEST_CASE("A tilted normal texture shades as the tilted normal would",
          "[render][gpu][lighting][normal_map]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "normal map test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // With a bitangent sign of -1, the texture's up is the square's down.
    const float bitangentSign = GENERATE(1.0F, -1.0F);
    const real::render::Texture tilted =
        plainTexture(*renderer, kTiltedNormal, real::render::ColorEncoding::Linear);
    const real::render::Mesh square = tangentSquare(*renderer, {kRight, bitangentSign});
    real::render::Material material = matte(kLitBaseColor);
    material.normalTexture = &tilted;

    const glm::ivec4 pixel =
        slantlyLitCentre(*renderer, square, material, translation(kSquareCentre));

    CAPTURE(bitangentSign);
    const glm::vec3 normal =
        mappedNormal(kTiltedNormal, 1.0F, kRight, kUp * bitangentSign, kFacingCamera);
    CHECK(closeTo(pixel,
                  bytesOf(referenceAt(material, normal, kSquareCentre, kSlantedLight).total())));
    // The sign matters: with the other one, the normal would lean up instead of down, or down
    // instead of up.
    const glm::vec3 otherSign =
        mappedNormal(kTiltedNormal, 1.0F, kRight, -kUp * bitangentSign, kFacingCamera);
    CHECK_FALSE(within(
        pixel, bytesOf(referenceAt(material, otherSign, kSquareCentre, kSlantedLight).total()), 3));
}

TEST_CASE("Normal scale multiplies how far a normal texture tilts the normal",
          "[render][gpu][lighting][normal_map]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "normal map test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const float scale = GENERATE(0.0F, 0.5F, 2.0F);
    const real::render::Texture tilted =
        plainTexture(*renderer, kTiltedNormal, real::render::ColorEncoding::Linear);
    const real::render::Mesh square = tangentSquare(*renderer, {kRight, 1.0F});
    real::render::Material material = matte(kLitBaseColor);
    material.normalTexture = &tilted;
    material.normalScale = scale;

    const glm::ivec4 pixel =
        slantlyLitCentre(*renderer, square, material, translation(kSquareCentre));

    CAPTURE(scale);
    const glm::vec3 normal = mappedNormal(kTiltedNormal, scale, kRight, kUp, kFacingCamera);
    CHECK(closeTo(pixel,
                  bytesOf(referenceAt(material, normal, kSquareCentre, kSlantedLight).total())));
}

TEST_CASE("A mirrored drawable's normal texture tilts its normal as the mirror image of the mesh",
          "[render][gpu][lighting][normal_map]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "normal map test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Texture tilted =
        plainTexture(*renderer, kTiltedNormal, real::render::ColorEncoding::Linear);
    // Clockwise, so that it faces the camera once mirrored.
    const real::render::Mesh square = tangentSquare(*renderer, {kRight, 1.0F}, true);
    real::render::Material material = matte(kLitBaseColor);
    material.normalTexture = &tilted;
    const glm::mat4 mirrored = glm::scale(translation(kSquareCentre), glm::vec3{-1.0F, 1.0F, 1.0F});

    const glm::ivec4 pixel = slantlyLitCentre(*renderer, square, material, mirrored);

    // The mirror turns the tangent to the left, but the texture's up is still up.
    const glm::vec3 normal = mappedNormal(kTiltedNormal, 1.0F, -kRight, kUp, kFacingCamera);
    CHECK(closeTo(pixel,
                  bytesOf(referenceAt(material, normal, kSquareCentre, kSlantedLight).total())));
    const glm::vec3 unmirrored = mappedNormal(kTiltedNormal, 1.0F, -kRight, -kUp, kFacingCamera);
    CHECK_FALSE(within(
        pixel, bytesOf(referenceAt(material, unmirrored, kSquareCentre, kSlantedLight).total()),
        3));
}

namespace {

// The shadow tests (docs/adr/0028-directional-light-shadows.md) look from rightAngleCamera() at a
// level floor a metre below it, lit by the lighting tests' light travelling straight down, with a
// small level square held above the floor three metres ahead, which casts its shadow on the floor
// straight below it. Both face up, towards the light, and their corners are given in world space
// with no transform, so that the floor's depth seen from the light is the same in the shadow map as
// where the floor is shaded.
constexpr float kFloorHeight = -1.0F;
const glm::vec3 kUnderTheCaster{0.0F, kFloorHeight, -3.0F};
// To the side of kUnderTheCaster, where nothing stands between the floor and the light.
const glm::vec3 kBesideTheCaster{1.5F, kFloorHeight, -3.0F};
const glm::vec3 kFacingUp{0.0F, 1.0F, 0.0F};

const real::render::DirectionalLight kOverheadLight{
    .direction = {0.0F, -1.0F, 0.0F}, .color = kLitLightColor, .illuminance = kLitIlluminance};

// A level square facing up, centre where it is, reaching halfSize metres to each side along X and
// Z, its corners in world space.
real::render::Mesh levelSquare(real::render::Renderer& renderer, glm::vec3 centre, float halfSize) {
    const auto at = [&centre](float x, float z) {
        return real::render::Vertex{.position = centre + glm::vec3{x, 0.0F, z},
                                    .normal = {0.0F, 1.0F, 0.0F},
                                    .uv = {0.0F, 0.0F}};
    };
    // Counterclockwise seen from above: +X then -Z turns left, towards +Y.
    const std::array corners{at(-halfSize, halfSize), at(halfSize, halfSize),
                             at(halfSize, -halfSize), at(-halfSize, -halfSize)};
    constexpr std::array<std::uint32_t, 6> kIndices{0, 1, 2, 0, 2, 3};
    return makeMesh(renderer, corners, kIndices);
}

// The floor: 20 metres wide and 30 deep, from the camera forward.
real::render::Mesh floorUnderTheCamera(real::render::Renderer& renderer) {
    return levelSquare(renderer, {0.0F, kFloorHeight, -15.0F}, 15.0F);
}

// A frame of the floor and the given caster, lit by kOverheadLight and kLitAmbientLight, with the
// given shadows, and nothing tone mapped. The floor is matte(kLitBaseColor), and so is the caster
// unless it is given another material.
real::render::FrameCapture
captureShadowScene(real::render::Renderer& renderer, const real::render::Mesh& floor,
                   const real::render::Mesh& caster, const real::render::Shadows& shadows,
                   const real::render::Material& casterMaterial = matte(kLitBaseColor)) {
    const std::array drawables{
        real::render::Drawable{.mesh = &floor, .material = matte(kLitBaseColor)},
        real::render::Drawable{.mesh = &caster, .material = casterMaterial},
    };
    auto capture = renderer.captureFrame({.camera = rightAngleCamera(),
                                          .drawables = drawables,
                                          .light = kOverheadLight,
                                          .ambient = kLitAmbientLight,
                                          .shadows = shadows,
                                          .toneMapper = real::render::ToneMapper::None});
    REQUIRE(capture.has_value());
    return std::move(*capture);
}

// What the reference gives the floor at a point, lit by kOverheadLight and kLitAmbientLight.
shading::Shading floorAt(glm::vec3 point) {
    return referenceAt(matte(kLitBaseColor), kFacingUp, point, kOverheadLight);
}

// Only the ambient light: what the reference says a point in shadow gets.
glm::ivec4 shadowedFloorAt(glm::vec3 point) {
    const shading::Shading reference = floorAt(point);
    return bytesOf(reference.ambientDiffuse + reference.ambientSpecular);
}

glm::ivec4 litFloorAt(glm::vec3 point) {
    return bytesOf(floorAt(point).total());
}

} // namespace

TEST_CASE("A square held above the floor shadows the floor below it from the directional light",
          "[render][gpu][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "shadow test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const real::render::Mesh caster =
        levelSquare(*renderer, kUnderTheCaster + glm::vec3{0.0F, 0.5F, 0.0F}, 0.3F);
    const real::render::FrameCapture capture =
        captureShadowScene(*renderer, floor, caster, real::render::Shadows{});

    // The two differ, or the test could not tell shadow from light.
    REQUIRE(shadowedFloorAt(kUnderTheCaster) != litFloorAt(kUnderTheCaster));
    CHECK(closeTo(pixelAt(capture, ndcOf(kUnderTheCaster, capture)),
                  shadowedFloorAt(kUnderTheCaster)));
    CHECK(
        closeTo(pixelAt(capture, ndcOf(kBesideTheCaster, capture)), litFloorAt(kBesideTheCaster)));
}

TEST_CASE("Something above the camera's view still shadows what the camera sees",
          "[render][gpu][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "shadow test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Six metres up, three ahead: twice as high as the right-angle view reaches there.
    const glm::vec3 casterCentre = kUnderTheCaster + glm::vec3{0.0F, 7.0F, 0.0F};
    REQUIRE(casterCentre.y / -casterCentre.z > 1.0F);
    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const real::render::Mesh caster = levelSquare(*renderer, casterCentre, 0.3F);
    const real::render::FrameCapture capture =
        captureShadowScene(*renderer, floor, caster, real::render::Shadows{});

    CHECK(closeTo(pixelAt(capture, ndcOf(kUnderTheCaster, capture)),
                  shadowedFloorAt(kUnderTheCaster)));
}

TEST_CASE("Beyond the shadow distance a point is lit, whatever stands between it and the light",
          "[render][gpu][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "shadow test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const real::render::Mesh caster =
        levelSquare(*renderer, kUnderTheCaster + glm::vec3{0.0F, 0.5F, 0.0F}, 0.3F);
    // The point under the caster is three metres in front of the camera.
    const real::render::FrameCapture capture =
        captureShadowScene(*renderer, floor, caster, {.enabled = true, .distance = 2.0F});

    CHECK(closeTo(pixelAt(capture, ndcOf(kUnderTheCaster, capture)), litFloorAt(kUnderTheCaster)));
}

TEST_CASE("With shadows off, nothing blocks the directional light", "[render][gpu][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "shadow test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const real::render::Mesh caster =
        levelSquare(*renderer, kUnderTheCaster + glm::vec3{0.0F, 0.5F, 0.0F}, 0.3F);
    const real::render::FrameCapture capture =
        captureShadowScene(*renderer, floor, caster, {.enabled = false});

    CHECK(closeTo(pixelAt(capture, ndcOf(kUnderTheCaster, capture)), litFloorAt(kUnderTheCaster)));
    CHECK(
        closeTo(pixelAt(capture, ndcOf(kBesideTheCaster, capture)), litFloorAt(kBesideTheCaster)));
}

TEST_CASE("A renderer with a smaller shadow map still casts shadows", "[render][gpu][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "shadow test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window, {.shadowMapSize = 512});
    REQUIRE(renderer.has_value());

    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    // A larger caster, so that it still covers several of the coarser texels, each about 0.4 m
    // across in this view.
    const real::render::Mesh caster =
        levelSquare(*renderer, kUnderTheCaster + glm::vec3{0.0F, 0.5F, 0.0F}, 0.8F);
    const real::render::FrameCapture capture =
        captureShadowScene(*renderer, floor, caster, real::render::Shadows{});

    CHECK(closeTo(pixelAt(capture, ndcOf(kUnderTheCaster, capture)),
                  shadowedFloorAt(kUnderTheCaster)));
    CHECK(
        closeTo(pixelAt(capture, ndcOf(kBesideTheCaster, capture)), litFloorAt(kBesideTheCaster)));
}

namespace {

// Whether every pixel of two captures of the same size is within the given number of steps of
// the other's in every channel.
bool everyPixelWithin(const real::render::FrameCapture& actual,
                      const real::render::FrameCapture& expected, int steps) {
    if (actual.pixelSize != expected.pixelSize) {
        return false;
    }
    for (std::size_t offset = 0; offset < actual.pixels.size(); ++offset) {
        if (std::abs(static_cast<int>(actual.pixels.at(offset)) -
                     static_cast<int>(expected.pixels.at(offset))) > steps) {
            return false;
        }
    }
    return true;
}

// A frame of the floor alone, lit by the given light and kLitAmbientLight, with the given shadows,
// and nothing tone mapped.
real::render::FrameCapture captureFloor(real::render::Renderer& renderer,
                                        const real::render::Mesh& floor,
                                        const real::render::DirectionalLight& light,
                                        const real::render::Shadows& shadows) {
    const std::array drawables{
        real::render::Drawable{.mesh = &floor, .material = matte(kLitBaseColor)}};
    auto capture = renderer.captureFrame({.camera = rightAngleCamera(),
                                          .drawables = drawables,
                                          .light = light,
                                          .ambient = kLitAmbientLight,
                                          .shadows = shadows,
                                          .toneMapper = real::render::ToneMapper::None});
    REQUIRE(capture.has_value());
    return std::move(*capture);
}

} // namespace

TEST_CASE("A floor the light grazes at 10 degrees does not shadow itself",
          "[render][gpu][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "shadow test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // 10 degrees below level, travelling away from the camera and to the right, so that the floor's
    // depth seen from the light changes along both of the shadow map's axes.
    const float elevation = std::numbers::pi_v<float> / 18.0F;
    const real::render::DirectionalLight light{.direction = {std::cos(elevation) * 0.6F,
                                                             -std::sin(elevation),
                                                             -std::cos(elevation) * 0.8F},
                                               .color = kLitLightColor,
                                               .illuminance = kLitIlluminance};
    const real::render::Mesh floor = floorUnderTheCamera(*renderer);

    // With nothing between the floor and the light, every pixel is as lit as with shadows off.
    const real::render::FrameCapture shadowed =
        captureFloor(*renderer, floor, light, real::render::Shadows{});
    const real::render::FrameCapture unshadowed =
        captureFloor(*renderer, floor, light, {.enabled = false});
    CHECK(everyPixelWithin(shadowed, unshadowed, 1));
}

TEST_CASE("A shadow's edge goes from shadowed to lit through values in between",
          "[render][gpu][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "shadow test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const real::render::Mesh caster =
        levelSquare(*renderer, kUnderTheCaster + glm::vec3{0.0F, 0.5F, 0.0F}, 0.3F);
    const real::render::FrameCapture capture =
        captureShadowScene(*renderer, floor, caster, real::render::Shadows{});

    // Along the floor from under the caster's middle to beside it, a centimetre at a time, across
    // the caster's edge 0.3 m out.
    bool startsShadowed = false;
    bool endsLit = false;
    int inBetween = 0;
    constexpr int kSteps = 150;
    for (int step = 0; step <= kSteps; ++step) {
        const glm::vec3 point =
            glm::mix(kUnderTheCaster, kBesideTheCaster, static_cast<float>(step) / kSteps);
        const glm::ivec4 pixel = pixelAt(capture, ndcOf(point, capture));
        const glm::ivec4 shadowed = shadowedFloorAt(point);
        const glm::ivec4 lit = litFloorAt(point);
        if (step == 0) {
            startsShadowed = closeTo(pixel, shadowed);
        }
        if (step == kSteps) {
            endsLit = closeTo(pixel, lit);
        }
        // Green is the channel the light changes most.
        if (pixel.y > shadowed.y + 1 && pixel.y < lit.y - 1) {
            ++inBetween;
        }
    }
    CHECK(startsShadowed);
    CHECK(endsLit);
    CHECK(inBetween >= 1);
}

TEST_CASE("A depth bias set on one frame applies to that frame alone", "[render][gpu][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "shadow test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const real::render::Mesh caster =
        levelSquare(*renderer, kUnderTheCaster + glm::vec3{0.0F, 0.5F, 0.0F}, 0.3F);
    const auto underTheCaster = [&](const real::render::Shadows& shadows) {
        const real::render::FrameCapture capture =
            captureShadowScene(*renderer, floor, caster, shadows);
        return pixelAt(capture, ndcOf(kUnderTheCaster, capture));
    };

    // Far more than the half metre between the caster and the floor, at the caster's depth in the
    // shadow map, so that the caster is pushed beyond the floor and shadows nothing.
    const real::render::Shadows pushedAway{.constantDepthBias = 10'000'000};
    CHECK(closeTo(underTheCaster(real::render::Shadows{}), shadowedFloorAt(kUnderTheCaster)));
    CHECK(closeTo(underTheCaster(pushedAway), litFloorAt(kUnderTheCaster)));
    CHECK(closeTo(underTheCaster(real::render::Shadows{}), shadowedFloorAt(kUnderTheCaster)));
}

TEST_CASE("With the cascade tint on, the floor near the camera is tinted as the first cascade and "
          "near the shadow distance as the last",
          "[render][gpu][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "shadow test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // The floor alone reaches 30 metres ahead, so the shadow distance is brought within it.
    const real::render::Shadows plain{.distance = 20.0F};
    real::render::Shadows tinted = plain;
    tinted.tintCascades = true;
    const glm::vec3 nearTheCamera{0.0F, kFloorHeight, -1.2F};
    const glm::vec3 nearTheShadowDistance{0.0F, kFloorHeight, -18.0F};
    const auto slices =
        real::render::cascadeSlices(rightAngleCamera().nearPlane, plain.distance, plain.splitBlend);
    REQUIRE(-nearTheCamera.z < slices.front().farDistance);
    REQUIRE(-nearTheShadowDistance.z > slices.back().nearDistance);

    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const real::render::FrameCapture plainCapture =
        captureFloor(*renderer, floor, kOverheadLight, plain);
    const real::render::FrameCapture tintedCapture =
        captureFloor(*renderer, floor, kOverheadLight, tinted);
    const auto pixels = [&](glm::vec3 point) {
        return std::pair{pixelAt(plainCapture, ndcOf(point, plainCapture)),
                         pixelAt(tintedCapture, ndcOf(point, tintedCapture))};
    };

    // The first cascade's tint keeps red and cuts green and blue; the last's keeps red and green
    // and cuts blue. A cut channel is well darker even after sRGB encoding.
    constexpr int kCut = 40;
    const auto [nearPlain, nearTinted] = pixels(nearTheCamera);
    CAPTURE(nearPlain.x, nearPlain.y, nearPlain.z, nearTinted.x, nearTinted.y, nearTinted.z);
    CHECK(std::abs(nearTinted.x - nearPlain.x) <= 1);
    CHECK(nearTinted.y < nearPlain.y - kCut);
    CHECK(nearTinted.z < nearPlain.z - kCut);
    const auto [farPlain, farTinted] = pixels(nearTheShadowDistance);
    CAPTURE(farPlain.x, farPlain.y, farPlain.z, farTinted.x, farTinted.y, farTinted.z);
    CHECK(std::abs(farTinted.x - farPlain.x) <= 1);
    CHECK(std::abs(farTinted.y - farPlain.y) <= 1);
    CHECK(farTinted.z < farPlain.z - kCut);
}

namespace {

// The renderer's BRDF lookup table, read back through REQUIRE.
std::vector<glm::vec2> brdfLookupTable() {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "BRDF lookup table test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());
    auto table = real::render::detail::readBrdfLookupTable(*renderer);
    REQUIRE(table.has_value());
    constexpr auto kSize = static_cast<std::size_t>(real::render::detail::kBrdfLookupTableSize);
    REQUIRE(table->size() == kSize * kSize);
    return std::move(*table);
}

// Matches a float within margin of the expected value; Catch compares in double.
Catch::Matchers::WithinAbsMatcher near(float expected, double margin) {
    return Catch::Matchers::WithinAbs(static_cast<double>(expected), margin);
}

// The texel at column x, N·V, and row y, roughness.
glm::vec2 texelAt(const std::vector<glm::vec2>& table, int x, int y) {
    constexpr int kSize = real::render::detail::kBrdfLookupTableSize;
    return table.at((static_cast<std::size_t>(y) * kSize) + static_cast<std::size_t>(x));
}

// The N·V or roughness at the centre of a texel's column or row.
float texelCentre(int index) {
    return (static_cast<float>(index) + 0.5F) /
           static_cast<float>(real::render::detail::kBrdfLookupTableSize);
}

// The same integral as the table's, worked out independently of its importance sampling: the
// specular BRDF × N·L summed over a fine grid of directions L in spherical coordinates around the
// normal, in double precision, with the midpoint rule.
glm::dvec2 integratedByQuadrature(double nDotV, double roughness) {
    constexpr int kSteps = 1024;
    constexpr double kPi = std::numbers::pi;
    const double alpha = roughness * roughness;
    const double alphaSquared = alpha * alpha;
    const glm::dvec3 towardsView{std::sqrt(1.0 - (nDotV * nDotV)), 0.0, nDotV};
    const double thetaStep = (kPi / 2.0) / kSteps;
    const double phiStep = (2.0 * kPi) / kSteps;
    glm::dvec2 scaleBias{0.0};
    for (int i = 0; i < kSteps; ++i) {
        const double theta = (i + 0.5) * thetaStep;
        for (int j = 0; j < kSteps; ++j) {
            const double phi = (j + 0.5) * phiStep;
            const glm::dvec3 towardsLight{std::sin(theta) * std::cos(phi),
                                          std::sin(theta) * std::sin(phi), std::cos(theta)};
            const glm::dvec3 halfVector = glm::normalize(towardsView + towardsLight);
            const double nDotL = towardsLight.z;
            const double nDotH = halfVector.z;
            const double vDotH = glm::dot(towardsView, halfVector);
            const double denominator = (nDotH * nDotH * (alphaSquared - 1.0)) + 1.0;
            const double distribution = alphaSquared / (kPi * denominator * denominator);
            const double visibility =
                0.5 / ((nDotL * std::sqrt((nDotV * nDotV * (1.0 - alphaSquared)) + alphaSquared)) +
                       (nDotV * std::sqrt((nDotL * nDotL * (1.0 - alphaSquared)) + alphaSquared)));
            const double fresnel = std::pow(1.0 - vDotH, 5.0);
            const double weight =
                distribution * visibility * nDotL * std::sin(theta) * thetaStep * phiStep;
            scaleBias += glm::dvec2{(1.0 - fresnel) * weight, fresnel * weight};
        }
    }
    return scaleBias;
}

} // namespace

TEST_CASE("The BRDF lookup table is what the CPU reference integrates", "[render][gpu][brdf]") {
    const std::vector<glm::vec2> table = brdfLookupTable();

    // The GPU and the CPU take the same samples, so they differ only in float rounding and in the
    // 16-bit floats' last bit, which is under 0.0005 for values below 1.
    for (int y = 0; y < real::render::detail::kBrdfLookupTableSize; y += 7) {
        for (int x = 0; x < real::render::detail::kBrdfLookupTableSize; x += 7) {
            CAPTURE(x, y);
            const glm::vec2 actual = texelAt(table, x, y);
            const glm::vec2 expected = shading::brdfLookupTableTexel(x, y);
            CHECK_THAT(actual.x, near(expected.x, 1e-3));
            CHECK_THAT(actual.y, near(expected.y, 1e-3));
        }
    }
}

TEST_CASE("The BRDF lookup table agrees with Karis's analytic fit", "[render][gpu][brdf]") {
    const std::vector<glm::vec2> table = brdfLookupTable();

    // Only roughly: Karis fitted the table of a different visibility term, Schlick's approximation
    // of the separable Smith term with k = α / 2, which keeps less light than the height-correlated
    // one at high roughness near grazing and more at middling roughness head-on. The two part by
    // up to 0.24 there, where the quadrature test below confirms the table. The grid leaves out
    // N·V below 0.1, where the fit's grazing term falls away from both.
    constexpr double kTolerance = 0.25;
    for (int y = 0; y < real::render::detail::kBrdfLookupTableSize; y += 4) {
        for (int x = 0; x < real::render::detail::kBrdfLookupTableSize; x += 4) {
            const float nDotV = texelCentre(x);
            if (nDotV < 0.1F) {
                continue;
            }
            CAPTURE(nDotV, texelCentre(y));
            const glm::vec2 actual = texelAt(table, x, y);
            const glm::vec2 fit = shading::karisEnvironmentBrdf(texelCentre(y), nDotV);
            CHECK_THAT(actual.x, near(fit.x, kTolerance));
            CHECK_THAT(actual.y, near(fit.y, kTolerance));
        }
    }

    // Head-on and as smooth as the table goes, a mirror reflects all of F0 and adds nothing.
    constexpr int kLast = real::render::detail::kBrdfLookupTableSize - 1;
    CHECK_THAT(texelAt(table, kLast, 0).x, Catch::Matchers::WithinAbs(1.0, 0.002));
    CHECK_THAT(texelAt(table, kLast, 0).y, Catch::Matchers::WithinAbs(0.0, 0.002));
}

TEST_CASE("The BRDF lookup table holds the integral's known values", "[render][gpu][brdf]") {
    const std::vector<glm::vec2> table = brdfLookupTable();
    constexpr int kLast = real::render::detail::kBrdfLookupTableSize - 1;
    // The texel whose centre is nearest N·V = 0.5, roughness = 0.5: 63.5 / 128 = 0.496.
    constexpr int kHalf = (real::render::detail::kBrdfLookupTableSize / 2) - 1;

    SECTION("a mirror's, from Schlick's Fresnel alone") {
        // As roughness goes to 0 every microfacet faces along N, L is V mirrored, Vis × 4 N·L N·V
        // is 1, and the integral is F at V·H = N·V: scale 1 − (1 − N·V)^5, bias (1 − N·V)^5. The
        // first row's roughness, 1/256, is close enough.
        const float nDotV = texelCentre(kHalf);
        const float bias = std::pow(1.0F - nDotV, 5.0F);
        CHECK_THAT(texelAt(table, kHalf, 0).x, near(1.0F - bias, 0.002));
        CHECK_THAT(texelAt(table, kHalf, 0).y, near(bias, 0.002));
    }

    SECTION("the roughest head-on, in closed form") {
        // At roughness 1, D = 1/π and Vis = 1 / (2 (N·L + N·V)), so head-on the BRDF × N·L
        // integrates to 2π × ∫ μ / (2π (μ + 1)) dμ over 0 to 1 = 1 − ln 2 for F = 1, the sum of
        // the scale and the bias. The last texel's centre is 1/256 short of N·V = 1 and roughness
        // 1, which raises it by about 0.005.
        const glm::vec2 corner = texelAt(table, kLast, kLast);
        CHECK_THAT(corner.x + corner.y, Catch::Matchers::WithinAbs(1.0 - std::numbers::ln2, 0.01));
    }

    SECTION("at N·V = 0.5 and roughness 0.5, and at the roughest near grazing, from quadrature") {
        // Within what 1024 samples and 16-bit floats leave: the two differ by about 0.002 here.
        for (const auto [x, y] : {std::pair{kHalf, kHalf}, std::pair{16, 124}}) {
            CAPTURE(texelCentre(x), texelCentre(y));
            const glm::dvec2 expected = integratedByQuadrature(static_cast<double>(texelCentre(x)),
                                                               static_cast<double>(texelCentre(y)));
            CHECK_THAT(texelAt(table, x, y).x, Catch::Matchers::WithinAbs(expected.x, 0.005));
            CHECK_THAT(texelAt(table, x, y).y, Catch::Matchers::WithinAbs(expected.y, 0.005));
        }
    }
}

namespace {

namespace environment = real::render::detail;

using environment::EnvironmentCube;

// A panorama of the given size whose every pixel is the given colour.
std::vector<float> uniformPanorama(glm::ivec2 size, glm::vec3 color) {
    std::vector<float> pixels;
    pixels.reserve(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * 3);
    for (int pixel = 0; pixel < size.x * size.y; ++pixel) {
        pixels.insert(pixels.end(), {color.x, color.y, color.z});
    }
    return pixels;
}

// The direction the pixel at (column, row) of a panorama of the given size sees, through its
// centre, worked out from docs/math-conventions.md rather than with the renderer's own code.
glm::vec3 panoramaDirection(glm::ivec2 size, int column, int row) {
    const float u = (static_cast<float>(column) + 0.5F) / static_cast<float>(size.x);
    const float v = (static_cast<float>(row) + 0.5F) / static_cast<float>(size.y);
    const float theta = v * std::numbers::pi_v<float>;
    const float phi = (u - 0.5F) * 2.0F * std::numbers::pi_v<float>;
    return {std::sin(theta) * std::sin(phi), std::cos(theta), -std::sin(theta) * std::cos(phi)};
}

// One mip level of one of the environment's cubemaps, read back through REQUIRE.
std::vector<glm::vec4> cubeLevel(real::render::Renderer& renderer,
                                 const real::render::Environment& made, EnvironmentCube cube,
                                 int level) {
    auto texels = environment::readEnvironmentCube(renderer, made, cube, level);
    REQUIRE(texels.has_value());
    return std::move(*texels);
}

// The side of a cubemap's faces at a mip level.
int levelSide(int side, int level) {
    return std::max(side >> level, 1);
}

// The index of the first texel whose colour is not within the relative tolerance of the expected
// one, or whose alpha is not 1; none if every texel is.
std::optional<std::size_t> firstTexelNotNear(std::span<const glm::vec4> texels, glm::vec3 expected,
                                             float tolerance) {
    const auto notNear = [expected, tolerance](glm::vec4 texel) {
        const glm::vec3 difference = glm::abs(glm::vec3{texel} - expected);
        return glm::any(glm::greaterThan(difference, expected * tolerance)) || texel.w != 1.0F;
    };
    const auto found = std::ranges::find_if(texels, notNear);
    if (found == texels.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(found - texels.begin());
}

// The illuminance a uniform panorama is scaled to in the tests, and its colour, whose luminance
// is about 0.97 nits before scaling.
constexpr float kRequestedIlluminance = 1000.0F;
const glm::vec3 kUniformColor{0.5F, 1.0F, 2.0F};

// The colour kUniformColor becomes once scaled to kRequestedIlluminance: a uniform panorama of L
// nits gives a surface facing up π L lux.
glm::vec3 scaledUniformColor() {
    const float luminance =
        (0.2126F * kUniformColor.x) + (0.7152F * kUniformColor.y) + (0.0722F * kUniformColor.z);
    return kUniformColor * (kRequestedIlluminance / (std::numbers::pi_v<float> * luminance));
}

// An environment made from a small uniform panorama of kUniformColor, through REQUIRE.
real::render::Environment uniformEnvironment(real::render::Renderer& renderer) {
    const glm::ivec2 size{64, 32};
    const std::vector<float> pixels = uniformPanorama(size, kUniformColor);
    auto made = renderer.createEnvironment(
        {.size = size, .pixels = pixels, .illuminance = kRequestedIlluminance});
    REQUIRE(made.has_value());
    return std::move(*made);
}

} // namespace

TEST_CASE("An environment made from a uniform panorama holds its scaled colour in every cubemap",
          "[render][gpu][environment]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "environment test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());
    const real::render::Environment made = uniformEnvironment(*renderer);
    const glm::vec3 expected = scaledUniformColor();
    // 16-bit floats keep about three decimal digits.
    constexpr float kTolerance = 0.002F;

    SECTION("the source, at every level") {
        const int levels =
            std::bit_width(static_cast<unsigned int>(environment::kEnvironmentSourceSize));
        for (int level = 0; level < levels; ++level) {
            CAPTURE(level);
            const std::vector<glm::vec4> texels =
                cubeLevel(*renderer, made, EnvironmentCube::Source, level);
            const auto side =
                static_cast<std::size_t>(levelSide(environment::kEnvironmentSourceSize, level));
            REQUIRE(texels.size() == 6 * side * side);
            CHECK_FALSE(firstTexelNotNear(texels, expected, kTolerance).has_value());
        }
    }

    SECTION("the specular cubemap, at every roughness") {
        for (int level = 0; level < environment::kEnvironmentSpecularMipCount; ++level) {
            CAPTURE(level);
            const std::vector<glm::vec4> texels =
                cubeLevel(*renderer, made, EnvironmentCube::Specular, level);
            const auto side =
                static_cast<std::size_t>(levelSide(environment::kEnvironmentSpecularSize, level));
            REQUIRE(texels.size() == 6 * side * side);
            CHECK_FALSE(firstTexelNotNear(texels, expected, kTolerance).has_value());
        }
    }

    SECTION("the irradiance cubemap, as the illuminance in lux: π times the luminance") {
        const std::vector<glm::vec4> texels =
            cubeLevel(*renderer, made, EnvironmentCube::Irradiance, 0);
        constexpr auto kSide = static_cast<std::size_t>(environment::kEnvironmentIrradianceSize);
        REQUIRE(texels.size() == 6 * kSide * kSide);
        CHECK_FALSE(firstTexelNotNear(texels, std::numbers::pi_v<float> * expected, kTolerance)
                        .has_value());
    }
}

TEST_CASE("A panorama lit only towards +X lights only the source cubemap's +X face, where Direct3D "
          "puts it",
          "[render][gpu][environment]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "environment test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // A spot 10 degrees across around a direction towards +X, a little up and a little towards
    // −Z, so that it lands off the face's centre in a known corner, well inside the face: the face
    // reaches 45 degrees from its centre and the spot about 27.
    const glm::vec3 towardsSpot = glm::normalize(glm::vec3{1.0F, 0.3F, -0.3F});
    const glm::ivec2 size{256, 128};
    std::vector<float> pixels;
    for (int row = 0; row < size.y; ++row) {
        for (int column = 0; column < size.x; ++column) {
            const bool lit = glm::dot(panoramaDirection(size, column, row), towardsSpot) >
                             std::cos(glm::radians(10.0F));
            const float value = lit ? 1.0F : 0.0F;
            pixels.insert(pixels.end(), {value, value, value});
        }
    }
    auto made = renderer->createEnvironment(
        {.size = size, .pixels = pixels, .illuminance = 1000.0F, .luminanceCeiling = 1.0e9F});
    REQUIRE(made.has_value());

    const std::vector<glm::vec4> texels = cubeLevel(*renderer, *made, EnvironmentCube::Source, 0);
    constexpr auto kSide = static_cast<std::size_t>(environment::kEnvironmentSourceSize);
    REQUIRE(texels.size() == 6 * kSide * kSide);

    // Faces in Direct3D's order: +X first.
    const std::span all{texels};
    const std::span positiveX = all.first(kSide * kSide);
    const std::span otherFaces = all.subspan(kSide * kSide);
    CHECK(std::ranges::all_of(otherFaces, [](glm::vec4 texel) {
        return texel.x == 0.0F && texel.y == 0.0F && texel.z == 0.0F;
    }));

    // Direct3D's +X face sees (1, −t, −s) at (s, t), each from −1 at the face's left and top edges
    // to 1 at its right and bottom ones: the spot's centre is at s = 0.3 and t = −0.3, to the right
    // of the face's centre and above it.
    double total = 0.0;
    glm::dvec2 weighted{0.0, 0.0};
    for (const auto [index, texel] : std::views::enumerate(positiveX)) {
        const auto column = static_cast<std::size_t>(index) % kSide;
        const auto row = static_cast<std::size_t>(index) / kSide;
        const auto brightness = static_cast<double>(texel.x);
        total += brightness;
        weighted += brightness *
                    glm::dvec2{static_cast<double>(column) + 0.5, static_cast<double>(row) + 0.5};
    }
    REQUIRE(total > 0.0);
    const glm::dvec2 centre = weighted / total / static_cast<double>(kSide);
    CHECK_THAT(centre.x, Catch::Matchers::WithinAbs(0.65, 0.02));
    CHECK_THAT(centre.y, Catch::Matchers::WithinAbs(0.35, 0.02));
}

TEST_CASE("An environment still reads back after it and its renderer are moved, and may be "
          "destroyed right after a frame",
          "[render][gpu][environment]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "environment test", .hidden = true});
    REQUIRE(window.has_value());
    auto created = real::render::Renderer::create(*window);
    REQUIRE(created.has_value());
    real::render::Renderer renderer = std::move(*created);

    {
        real::render::Environment first = uniformEnvironment(renderer);
        real::render::Environment moved = std::move(first);
        REQUIRE(renderer.renderFrame({}).has_value());
        const std::vector<glm::vec4> smallest = cubeLevel(
            renderer, moved, EnvironmentCube::Source,
            std::bit_width(static_cast<unsigned int>(environment::kEnvironmentSourceSize)) - 1);
        REQUIRE(smallest.size() == 6);
        CHECK_FALSE(firstTexelNotNear(smallest, scaledUniformColor(), 0.002F).has_value());
        REQUIRE(renderer.renderFrame({}).has_value());
    }
    for (int frame = 0; frame < 5; ++frame) {
        REQUIRE(renderer.renderFrame({}).has_value());
    }
    // The renderer is destroyed last; one that outlived an environment would fail an assertion.
}

TEST_CASE("Making an environment, drawing it and lighting with it pass GPU-based validation",
          "[render][gpu][environment]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "environment test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window, {.gpuBasedValidation = true});
    REQUIRE(renderer.has_value());

    // Any message from the debug layer fails an assertion, drawing the environment behind the
    // scene and sampling its cubemaps to light a drawable included.
    const real::render::Environment made = uniformEnvironment(*renderer);
    const real::render::Mesh triangle = counterclockwiseTriangle(*renderer);
    const std::array drawables{
        drawableOf(triangle, {0.8F, 0.1F, 0.1F, 1.0F}, translation(kTriangleOffset))};
    REQUIRE(renderer
                ->renderFrame(
                    {.camera = rightAngleCamera(), .drawables = drawables, .environment = &made})
                .has_value());
}

TEST_CASE("An environment made from the sunny 2K panorama gives a surface facing up the "
          "illuminance asked for",
          "[render][gpu][environment]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "environment test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());
    const auto panorama = real::asset::loadHdrImage(std::filesystem::path{REAL_ASSETS_DIR} /
                                                    "qwantani_noon_puresky_2k.hdr");
    REQUIRE(panorama.has_value());

    // The defaults: the illuminance of a clear sky, and the ceiling chosen for this panorama.
    const real::render::EnvironmentDesc desc{.size = panorama->size, .pixels = panorama->pixels};
    auto made = renderer->createEnvironment(desc);
    REQUIRE(made.has_value());

    // The four texels around the centre of the irradiance cubemap's +Y face face within 3 degrees
    // of straight up, which changes what they receive from this sky by well under a percent.
    const std::vector<glm::vec4> irradiance =
        cubeLevel(*renderer, *made, EnvironmentCube::Irradiance, 0);
    constexpr auto kSide = static_cast<std::size_t>(environment::kEnvironmentIrradianceSize);
    constexpr std::size_t kPositiveY = 2;
    glm::vec3 upward{0.0F};
    for (const std::size_t row : {(kSide / 2) - 1, kSide / 2}) {
        for (const std::size_t column : {(kSide / 2) - 1, kSide / 2}) {
            upward +=
                glm::vec3{irradiance.at((kPositiveY * kSide * kSide) + (row * kSide) + column)} /
                4.0F;
        }
    }
    const float illuminance = (0.2126F * upward.x) + (0.7152F * upward.y) + (0.0722F * upward.z);
    CHECK_THAT(illuminance, Catch::Matchers::WithinRel(desc.illuminance, 0.03F));

    // The clamped sun fits the cubemaps' 16-bit floats: nothing became infinite.
    const std::vector<glm::vec4> source = cubeLevel(*renderer, *made, EnvironmentCube::Source, 0);
    CHECK(std::ranges::all_of(source, [](glm::vec4 texel) {
        return glm::all(glm::lessThanEqual(glm::abs(texel), glm::vec4{65'504.0F}));
    }));
}

namespace {

// An EV100 that brings kUniformColor, scaled to kRequestedIlluminance, to about (0.27, 0.53, 1.07)
// once exposed: bright enough that PBR Neutral compresses its blue channel.
constexpr float kBackgroundEv100 = 9.0F;

// rightAngleCamera(), exposed for the environments in the tests below.
real::render::Camera backgroundCamera() {
    real::render::Camera camera = rightAngleCamera();
    camera.ev100 = kBackgroundEv100;
    return camera;
}

// A panorama of the given size that is 1 wherever it looks towards +X and 0 everywhere else.
std::vector<float> positiveXHalfPanorama(glm::ivec2 size) {
    std::vector<float> pixels;
    pixels.reserve(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * 3);
    for (int row = 0; row < size.y; ++row) {
        for (int column = 0; column < size.x; ++column) {
            const float value = panoramaDirection(size, column, row).x > 0.0F ? 1.0F : 0.0F;
            pixels.insert(pixels.end(), {value, value, value});
        }
    }
    return pixels;
}

// Whether a pixel shows the bright half of positiveXHalfPanorama(), which comes out of the tone
// mapper well above mid-grey, rather than its black half.
bool bright(glm::ivec4 pixel) {
    return glm::all(glm::greaterThan(glm::ivec3{pixel}, glm::ivec3{128}));
}

constexpr glm::ivec4 kBlack{0, 0, 0, 255};

} // namespace

TEST_CASE("A uniform environment fills every pixel no drawable covers with its exposed, "
          "tone-mapped colour, and leaves covered pixels as they were",
          "[render][gpu][environment]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "background test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());
    const real::render::Environment made = uniformEnvironment(*renderer);
    const real::render::Mesh triangle = counterclockwiseTriangle(*renderer);
    const std::array drawables{
        drawableOf(triangle, {0.8F, 0.1F, 0.1F, 1.0F}, translation(kTriangleOffset))};

    // The environment lights the triangle whether it is shown or not, so the frame without the
    // background still has it.
    real::render::FrameDesc frame{.camera = backgroundCamera(),
                                  .drawables = drawables,
                                  .environment = &made,
                                  .showEnvironment = false};
    const auto without = renderer->captureFrame(frame);
    frame.showEnvironment = true;
    const auto with = renderer->captureFrame(frame);
    REQUIRE(without.has_value());
    REQUIRE(with.has_value());
    REQUIRE(with->pixels.size() == without->pixels.size());

    // The default tone mapper, PBR Neutral, maps the exposed colour; the back buffer's view
    // encodes it to sRGB. 16-bit floats in the cubemap and the high dynamic range target leave
    // the result within two steps.
    const glm::vec3 exposed = scaledUniformColor() * real::render::exposureMultiplier(frame.camera);
    const glm::ivec4 background = expectedBytes(glm::vec4{pbrNeutral(exposed), 1.0F});
    const glm::ivec4 cleared = expectedBytes(frame.clearColor);
    CAPTURE(background);

    // A pixel left at the clear colour without the environment is one no drawable covers.
    std::size_t uncovered = 0;
    std::size_t covered = 0;
    std::size_t wrongBackground = 0;
    std::size_t changedCover = 0;
    for (std::size_t offset = 0; offset < with->pixels.size(); offset += 4) {
        const auto pixel = [offset](const real::render::FrameCapture& capture) {
            return glm::ivec4{capture.pixels.at(offset), capture.pixels.at(offset + 1),
                              capture.pixels.at(offset + 2), capture.pixels.at(offset + 3)};
        };
        if (pixel(*without) == cleared) {
            ++uncovered;
            wrongBackground += within(pixel(*with), background, 2) ? 0 : 1;
        } else {
            ++covered;
            changedCover += pixel(*with) == pixel(*without) ? 0 : 1;
        }
    }
    CHECK(uncovered > 0);
    CHECK(covered > 0);
    CHECK(wrongBackground == 0);
    CHECK(changedCover == 0);
}

TEST_CASE("An environment bright only towards +X shows on the right of a camera looking along -Z, "
          "and a positive quarter turn of yaw brings it in front",
          "[render][gpu][environment]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "background test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());
    const glm::ivec2 size{256, 128};
    const std::vector<float> pixels = positiveXHalfPanorama(size);
    auto made = renderer->createEnvironment(
        {.size = size, .pixels = pixels, .illuminance = 1000.0F, .luminanceCeiling = 1.0e9F});
    REQUIRE(made.has_value());

    real::render::FrameDesc frame{.camera = backgroundCamera(), .environment = &*made};
    // Halfway to the window's left and right edges, on the horizon: the camera's right, +X, and
    // its left, −X, each turned towards −Z.
    const glm::vec2 left{-0.5F, 0.0F};
    const glm::vec2 right{0.5F, 0.0F};

    SECTION("without yaw, the right half is bright and the left black") {
        const auto capture = renderer->captureFrame(frame);
        REQUIRE(capture.has_value());
        CHECK(bright(pixelAt(*capture, right)));
        CHECK(pixelAt(*capture, left) == kBlack);
    }

    SECTION("a yaw of pi/2 turns what was towards +X to −Z, in front of the camera") {
        // A positive yaw turns counterclockwise seen from above. A negative one would turn the
        // bright half behind the camera and leave both sides black.
        frame.environmentYaw = std::numbers::pi_v<float> / 2.0F;
        const auto capture = renderer->captureFrame(frame);
        REQUIRE(capture.has_value());
        CHECK(bright(pixelAt(*capture, left)));
        CHECK(bright(pixelAt(*capture, right)));
    }

    SECTION("a camera that has moved far away sees the same background") {
        const auto still = renderer->captureFrame(frame);
        frame.camera.position = {100.0F, -50.0F, 30.0F};
        const auto moved = renderer->captureFrame(frame);
        REQUIRE(still.has_value());
        REQUIRE(moved.has_value());
        CHECK(moved->pixels == still->pixels);
    }
}

TEST_CASE("With the environment hidden, the clear colour shows where no drawable covers",
          "[render][gpu][environment]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "background test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());
    const real::render::Environment made = uniformEnvironment(*renderer);

    const glm::vec4 clearColor{0.002F, 0.214F, 0.5F, 1.0F};
    const auto capture = renderer->captureFrame({.clearColor = clearColor,
                                                 .camera = backgroundCamera(),
                                                 .environment = &made,
                                                 .showEnvironment = false});
    REQUIRE(capture.has_value());
    CHECK(everyPixelIs(*capture, expectedBytes(clearColor)));
}

namespace {

// The environment lighting tests' camera: rightAngleCamera(), stopped down so that the scaled
// uniform environment, about (165, 330, 659) nits, is exposed to about (0.13, 0.27, 0.54), below
// 1 where the back buffer would clip it.
real::render::Camera environmentLitCamera() {
    real::render::Camera camera = rightAngleCamera();
    camera.ev100 = 10.0F;
    return camera;
}

// A panorama of the given size that is 1 within 5 degrees of a direction and 0 everywhere else.
std::vector<float> spotPanorama(glm::ivec2 size, glm::vec3 towardsSpot) {
    std::vector<float> pixels;
    pixels.reserve(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * 3);
    for (int row = 0; row < size.y; ++row) {
        for (int column = 0; column < size.x; ++column) {
            const bool lit = glm::dot(panoramaDirection(size, column, row),
                                      glm::normalize(towardsSpot)) > std::cos(glm::radians(5.0F));
            const float value = lit ? 1.0F : 0.0F;
            pixels.insert(pixels.end(), {value, value, value});
        }
    }
    return pixels;
}

// Where the light in a capture falls, in NDC: the average of every pixel's place weighted by the
// sum of its bytes, and how far, as the root of the weighted mean square distance, the light
// spreads around it.
struct LightSpot {
    glm::dvec2 centre{0.0, 0.0};
    double spread = 0.0;
};

LightSpot lightSpotOf(const real::render::FrameCapture& capture) {
    const auto ndc = [&capture](std::size_t x, std::size_t y) {
        const glm::dvec2 fraction =
            (glm::dvec2{static_cast<double>(x), static_cast<double>(y)} + 0.5) /
            glm::dvec2{capture.pixelSize};
        // Rows run from the top of the window down, and NDC y up it.
        return glm::dvec2{(fraction.x * 2.0) - 1.0, 1.0 - (fraction.y * 2.0)};
    };
    const auto width = static_cast<std::size_t>(capture.pixelSize.x);
    const auto height = static_cast<std::size_t>(capture.pixelSize.y);
    const auto weightAt = [&capture, width](std::size_t x, std::size_t y) {
        const std::size_t offset = ((y * width) + x) * 4;
        return static_cast<double>(capture.pixels.at(offset) + capture.pixels.at(offset + 1) +
                                   capture.pixels.at(offset + 2));
    };
    double total = 0.0;
    glm::dvec2 weighted{0.0, 0.0};
    for (std::size_t y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < width; ++x) {
            total += weightAt(x, y);
            weighted += weightAt(x, y) * ndc(x, y);
        }
    }
    REQUIRE(total > 0.0);
    LightSpot spot{.centre = weighted / total};
    double squared = 0.0;
    for (std::size_t y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < width; ++x) {
            const glm::dvec2 offset = ndc(x, y) - spot.centre;
            squared += weightAt(x, y) * glm::dot(offset, offset);
        }
    }
    spot.spread = std::sqrt(squared / total);
    return spot;
}

// What a white metal mirror of the given roughness, filling the view of a camera at the origin
// looking along -Z one metre in front of it and facing it, shows of an environment that is bright
// only within 5 degrees of a direction, turned by the yaw, with no other light.
real::render::FrameCapture mirrorOfSpot(real::render::Renderer& renderer, glm::vec3 towardsSpot,
                                        float yaw, float roughness) {
    const glm::ivec2 size{512, 256};
    const std::vector<float> pixels = spotPanorama(size, towardsSpot);
    // Bright enough that, with the camera's exposure, the spot comes to about 0.9 in a mirror.
    auto made = renderer.createEnvironment(
        {.size = size, .pixels = pixels, .illuminance = 10.0F, .luminanceCeiling = 1.0e9F});
    REQUIRE(made.has_value());
    const real::render::Mesh square = smallSquare(renderer);
    const std::array drawables{real::render::Drawable{
        .mesh = &square,
        .material = {.baseColor = {1.0F, 1.0F, 1.0F, 1.0F},
                     .metallic = 1.0F,
                     .roughness = roughness},
        .transform = glm::scale(translation({0.0F, 0.0F, -1.0F}), glm::vec3{50.0F, 50.0F, 1.0F})}};
    real::render::Camera camera = rightAngleCamera();
    camera.ev100 = 11.0F;
    auto capture = renderer.captureFrame({.camera = camera,
                                          .drawables = drawables,
                                          .light = {.illuminance = 0.0F},
                                          .environment = &*made,
                                          .environmentYaw = yaw,
                                          .showEnvironment = false,
                                          .shadows = {.enabled = false},
                                          .toneMapper = real::render::ToneMapper::None});
    REQUIRE(capture.has_value());
    return std::move(*capture);
}

} // namespace

TEST_CASE("A rough white dielectric under a uniform environment of L nits shows L times the "
          "exposure, whatever the ambient light",
          "[render][gpu][environment][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "environment light test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());
    const real::render::Environment made = uniformEnvironment(*renderer);

    const glm::vec3 centre{0.0F, 0.0F, -1.0F};
    const real::render::Material white = matte({1.0F, 1.0F, 1.0F, 1.0F});
    const real::render::Mesh square = smallSquare(*renderer);
    const std::array drawables{real::render::Drawable{
        .mesh = &square, .material = white, .transform = translation(centre)}};
    const real::render::Camera camera = environmentLitCamera();
    // The default ambient light, thousands of nits, would show far brighter if it were added. The
    // environment lights the square even when it is not shown behind it.
    const auto capture = renderer->captureFrame({.camera = camera,
                                                 .drawables = drawables,
                                                 .light = {.illuminance = 0.0F},
                                                 .environment = &made,
                                                 .showEnvironment = false,
                                                 .shadows = {.enabled = false},
                                                 .toneMapper = real::render::ToneMapper::None});
    REQUIRE(capture.has_value());

    // Its diffuse is L itself; on top of it comes the little a rough dielectric reflects as
    // specular, as it does under an ambient light of L from the sky and the ground alike.
    const glm::vec3 luminance = scaledUniformColor();
    const shading::Shading reference =
        referenceAt(white, kFacingCamera, centre, {.illuminance = 0.0F},
                    {.sky = luminance, .ground = luminance});
    REQUIRE(glm::all(glm::epsilonEqual(reference.ambientDiffuse, luminance, 1e-3F)));
    const glm::vec3 expected = reference.total() * real::render::exposureMultiplier(camera);
    CAPTURE(expected);
    // 16-bit floats in the cubemaps and the high dynamic range target.
    CHECK(within(pixelAt(*capture, ndcOf(centre, *capture)), bytesOf(expected), 2));
}

TEST_CASE("A smooth metal mirror shows an environment's bright spot where the reflection points, "
          "and a rough one spreads it wider",
          "[render][gpu][environment][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "environment light test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // A mirror facing +Z reflects a camera's ray through (x, y, −1) towards (x, y, 1), so a spot
    // towards (0.3, 0.2, 1) shows where the camera sees (0.3, 0.2, −1).
    const glm::vec3 towardsSpot{0.3F, 0.2F, 1.0F};
    const auto smooth = mirrorOfSpot(*renderer, towardsSpot, 0.0F, 0.0F);
    const glm::dvec2 expected{ndcOf({towardsSpot.x, towardsSpot.y, -1.0F}, smooth)};
    const LightSpot sharp = lightSpotOf(smooth);
    CAPTURE(expected, sharp.centre, sharp.spread);

    SECTION("a smooth mirror shows the spot where the reflection points") {
        CHECK_THAT(sharp.centre.x, Catch::Matchers::WithinAbs(expected.x, 0.02));
        CHECK_THAT(sharp.centre.y, Catch::Matchers::WithinAbs(expected.y, 0.02));
    }

    SECTION("turned by the yaw, the spot reflects where the turned direction points") {
        // A quarter turn counterclockwise seen from above takes (−1, 0.2, 0.3) to (0.3, 0.2, 1).
        const auto turned =
            mirrorOfSpot(*renderer, {-1.0F, 0.2F, 0.3F}, std::numbers::pi_v<float> / 2.0F, 0.0F);
        const LightSpot spot = lightSpotOf(turned);
        CAPTURE(spot.centre);
        CHECK_THAT(spot.centre.x, Catch::Matchers::WithinAbs(expected.x, 0.02));
        CHECK_THAT(spot.centre.y, Catch::Matchers::WithinAbs(expected.y, 0.02));
    }

    SECTION("a rough mirror spreads the spot wider around about the same place") {
        const LightSpot blurred = lightSpotOf(mirrorOfSpot(*renderer, towardsSpot, 0.0F, 0.5F));
        CAPTURE(blurred.centre, blurred.spread);
        CHECK(blurred.spread > 2.0 * sharp.spread);
        CHECK(glm::distance(blurred.centre, expected) < 0.1);
    }
}

namespace {

// The double-sided tests (docs/adr/0030-cut-out-and-transparent-materials.md) turn a drawable half
// a turn about +Y, so that its front faces away from rightAngleCamera() and the camera sees its
// back.
const glm::mat4 kTurnedAway =
    glm::rotate(translation(kSquareCentre), std::numbers::pi_v<float>, kUp);

real::render::Material doubleSided(real::render::Material material) {
    material.doubleSided = true;
    return material;
}

// A level square facing down, centre where it is, reaching halfSize metres to each side along X and
// Z, its corners in world space: levelSquare() seen from below.
real::render::Mesh downwardSquare(real::render::Renderer& renderer, glm::vec3 centre,
                                  float halfSize) {
    const auto at = [&centre](float x, float z) {
        return real::render::Vertex{.position = centre + glm::vec3{x, 0.0F, z},
                                    .normal = {0.0F, -1.0F, 0.0F},
                                    .uv = {0.0F, 0.0F}};
    };
    // Counterclockwise seen from below: levelSquare()'s corners in the other order.
    const std::array corners{at(-halfSize, halfSize), at(halfSize, halfSize),
                             at(halfSize, -halfSize), at(-halfSize, -halfSize)};
    constexpr std::array<std::uint32_t, 6> kIndices{0, 2, 1, 0, 3, 2};
    return makeMesh(renderer, corners, kIndices);
}

} // namespace

TEST_CASE("A square seen from behind is drawn only if its material is double-sided",
          "[render][gpu][double_sided]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "double-sided test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh square = smallSquare(*renderer);
    const glm::vec4 baseColor{0.6F, 0.3F, 0.1F, 1.0F};
    const glm::vec4 clearColor{0.0F, 0.0F, 1.0F, 1.0F};

    const std::array singleSided{real::render::Drawable{
        .mesh = &square, .material = matte(baseColor), .transform = kTurnedAway}};
    const auto hidden = renderer->captureFrame(unlitFrame(singleSided, clearColor));
    REQUIRE(hidden.has_value());
    CHECK(everyPixelIs(*hidden, expectedBytes(clearColor)));

    const std::array twoSided{real::render::Drawable{
        .mesh = &square, .material = doubleSided(matte(baseColor)), .transform = kTurnedAway}};
    const auto shown = renderer->captureFrame(unlitFrame(twoSided, clearColor));
    REQUIRE(shown.has_value());
    // Its back faces the camera, so with the normal flipped it is shaded as a front would be.
    CHECK(closeTo(pixelAt(*shown, ndcOf(kSquareCentre, *shown)), expectedBytes(unlit(baseColor))));
}

TEST_CASE("A double-sided square lit from the side the camera sees is as bright from behind as "
          "from the front",
          "[render][gpu][double_sided][lighting]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "double-sided test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Material material = doubleSided(matte(kLitBaseColor));
    const glm::mat4 facingCamera = translation(kSquareCentre);

    // From the front: the camera at the origin, the light reaching the square's front from above
    // and to the left.
    const real::render::DirectionalLight frontLight{
        .direction = {0.3F, -0.4F, -1.0F}, .color = kLitLightColor, .illuminance = kLitIlluminance};
    const glm::ivec4 front = litSquareCentre(*renderer, material, facingCamera, frontLight);

    // From behind: the camera and the light half a turn about +Y around the square's centre, so
    // that each sees its back as the front ones saw its front.
    const real::render::DirectionalLight backLight{
        .direction = {-0.3F, -0.4F, 1.0F}, .color = kLitLightColor, .illuminance = kLitIlluminance};
    real::render::Camera behind = rightAngleCamera();
    behind.position = {0.0F, 0.0F, -2.0F};
    behind.orientation = glm::angleAxis(std::numbers::pi_v<float>, kUp);
    const glm::ivec4 back =
        litSquareCentre(*renderer, material, facingCamera, backLight, kLitAmbientLight, behind);

    const shading::Shading reference =
        referenceAt(material, kFacingCamera, kSquareCentre, frontLight);
    // The light reaches the side the camera sees, or the test could not tell a flipped normal.
    REQUIRE(reference.directDiffuse != glm::vec3{0.0F});
    CHECK(closeTo(front, bytesOf(reference.total())));
    CHECK(closeTo(back, front));
}

TEST_CASE("A double-sided back face turns its whole tangent frame over, so its normal texture "
          "tilts the flipped normal",
          "[render][gpu][double_sided][normal_map]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "double-sided test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Texture tilted =
        plainTexture(*renderer, kTiltedNormal, real::render::ColorEncoding::Linear);
    const real::render::Mesh square = tangentSquare(*renderer, {kRight, 1.0F});
    real::render::Material material = doubleSided(matte(kLitBaseColor));
    material.normalTexture = &tilted;

    const glm::ivec4 pixel = slantlyLitCentre(*renderer, square, material, kTurnedAway);

    // Turned away, the front's tangent points left and its normal away from the camera; the back
    // is lit by that front's tilted normal, flipped.
    const glm::vec3 normal = -mappedNormal(kTiltedNormal, 1.0F, -kRight, kUp, -kFacingCamera);
    CHECK(closeTo(pixel,
                  bytesOf(referenceAt(material, normal, kSquareCentre, kSlantedLight).total())));
    // Flipping the normal alone would turn the bitangent over but leave the tangent as it was.
    const glm::vec3 normalOnly = mappedNormal(kTiltedNormal, 1.0F, -kRight, -kUp, kFacingCamera);
    CHECK_FALSE(within(
        pixel, bytesOf(referenceAt(material, normalOnly, kSquareCentre, kSlantedLight).total()),
        3));
}

TEST_CASE("A double-sided square casts a shadow whichever side faces the light, a single-sided "
          "one only from its front",
          "[render][gpu][double_sided][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "double-sided test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const glm::vec3 casterCentre = kUnderTheCaster + glm::vec3{0.0F, 0.5F, 0.0F};
    const real::render::Mesh facingUp = levelSquare(*renderer, casterCentre, 0.3F);
    const real::render::Mesh facingDown = downwardSquare(*renderer, casterCentre, 0.3F);
    const real::render::Material twoSided = doubleSided(matte(kLitBaseColor));
    REQUIRE(shadowedFloorAt(kUnderTheCaster) != litFloorAt(kUnderTheCaster));

    SECTION("double-sided, its front facing the light") {
        const real::render::FrameCapture capture =
            captureShadowScene(*renderer, floor, facingUp, real::render::Shadows{}, twoSided);
        CHECK(closeTo(pixelAt(capture, ndcOf(kUnderTheCaster, capture)),
                      shadowedFloorAt(kUnderTheCaster)));
    }
    SECTION("double-sided, its back facing the light") {
        const real::render::FrameCapture capture =
            captureShadowScene(*renderer, floor, facingDown, real::render::Shadows{}, twoSided);
        CHECK(closeTo(pixelAt(capture, ndcOf(kUnderTheCaster, capture)),
                      shadowedFloorAt(kUnderTheCaster)));
    }
    SECTION("single-sided, its back facing the light") {
        const real::render::FrameCapture capture =
            captureShadowScene(*renderer, floor, facingDown, real::render::Shadows{});
        CHECK(closeTo(pixelAt(capture, ndcOf(kUnderTheCaster, capture)),
                      litFloorAt(kUnderTheCaster)));
    }
}

namespace {

// The cut-out tests (docs/adr/0030-cut-out-and-transparent-materials.md) give a square a texture
// whose alpha changes across it, from left to right.

real::render::Material cutOut(real::render::Material material, float alphaCutoff) {
    material.alphaMode = real::render::AlphaMode::Cutout;
    material.alphaCutoff = alphaCutoff;
    return material;
}

// A texture one texel high whose texels are white with the given alphas, left to right, with its
// full mip chain, each level's texels the average of the two above them. The count of alphas must
// be a power of 2.
real::render::Texture alphaRow(real::render::Renderer& renderer,
                               std::span<const std::uint8_t> alphas) {
    REQUIRE(std::has_single_bit(alphas.size()));
    std::vector<std::vector<Texel>> levels;
    std::vector<Texel> level;
    for (const std::uint8_t alpha : alphas) {
        level.push_back({255, 255, 255, alpha});
    }
    while (true) {
        levels.push_back(level);
        if (level.size() == 1) {
            break;
        }
        std::vector<Texel> next;
        for (std::size_t index = 0; index < level.size(); index += 2) {
            const int sum = level.at(index).at(3) + level.at(index + 1).at(3);
            next.push_back({255, 255, 255, static_cast<std::uint8_t>((sum + 1) / 2)});
        }
        level = std::move(next);
    }
    return makeTexture(renderer, {static_cast<int>(alphas.size()), 1}, levels);
}

// Eight texels, the left four transparent and the right four opaque.
constexpr std::array<std::uint8_t, 8> kLeftHalfClear{0, 0, 0, 0, 255, 255, 255, 255};

// A square one metre across facing +Z, centred on its local origin, its texture's u running from 0
// on its left edge to 1 on its right one.
real::render::Mesh texturedSquare(real::render::Renderer& renderer) {
    const auto at = [](float x, float y) {
        return real::render::Vertex{
            .position = {x, y, 0.0F}, .normal = {0.0F, 0.0F, 1.0F}, .uv = {x + 0.5F, 0.5F - y}};
    };
    const std::array corners{at(-0.5F, -0.5F), at(0.5F, -0.5F), at(0.5F, 0.5F), at(-0.5F, 0.5F)};
    constexpr std::array<std::uint32_t, 6> kIndices{0, 1, 2, 0, 2, 3};
    return makeMesh(renderer, corners, kIndices);
}

// levelSquare(), its texture's u running from 0 on its -X edge to 1 on its +X one.
real::render::Mesh texturedLevelSquare(real::render::Renderer& renderer, glm::vec3 centre,
                                       float halfSize) {
    const auto at = [&centre, halfSize](float x, float z) {
        return real::render::Vertex{.position = centre + glm::vec3{x, 0.0F, z},
                                    .normal = {0.0F, 1.0F, 0.0F},
                                    .uv = {((x / halfSize) + 1.0F) / 2.0F, 0.0F}};
    };
    const std::array corners{at(-halfSize, halfSize), at(halfSize, halfSize),
                             at(halfSize, -halfSize), at(-halfSize, -halfSize)};
    constexpr std::array<std::uint32_t, 6> kIndices{0, 1, 2, 0, 2, 3};
    return makeMesh(renderer, corners, kIndices);
}

// The base colour the cut-out tests draw with, and the clear colour behind it.
const glm::vec4 kCutOutBaseColor{0.6F, 0.3F, 0.1F, 1.0F};
const glm::vec4 kBehindColor{0.0F, 0.0F, 1.0F, 1.0F};

// The fraction of the pixels across the middle row of texturedSquare() at kTriangleOffset that
// show something other than kBehindColor, leaving out the pixel at each edge, which the square
// covers only in part.
double coveredFraction(const real::render::FrameCapture& capture) {
    const float left = ndcOf(kTriangleOffset - glm::vec3{0.5F, 0.0F, 0.0F}, capture).x;
    const float right = ndcOf(kTriangleOffset + glm::vec3{0.5F, 0.0F, 0.0F}, capture).x;
    const auto column = [&capture](float ndcX) {
        return static_cast<int>((ndcX + 1.0F) / 2.0F * static_cast<float>(capture.pixelSize.x));
    };
    const glm::ivec4 behind = expectedBytes(kBehindColor);
    const float y = ndcOf(kTriangleOffset, capture).y;
    int covered = 0;
    int total = 0;
    for (int x = column(left) + 1; x < column(right); ++x) {
        const float ndcX =
            ((static_cast<float>(x) + 0.5F) / static_cast<float>(capture.pixelSize.x) * 2.0F) -
            1.0F;
        ++total;
        if (!closeTo(pixelAt(capture, {ndcX, y}), behind)) {
            ++covered;
        }
    }
    return static_cast<double>(covered) / static_cast<double>(total);
}

} // namespace

TEST_CASE("A cut-out square is drawn only where its texture's alpha reaches the cutoff",
          "[render][gpu][cut_out]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "cut-out test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Texture texture = alphaRow(*renderer, kLeftHalfClear);
    const real::render::Mesh square = texturedSquare(*renderer);
    const std::array drawables{
        real::render::Drawable{.mesh = &square,
                               .material = cutOut(matte(kCutOutBaseColor, &texture), 0.5F),
                               .transform = translation(kTriangleOffset)}};
    const auto capture = renderer->captureFrame(unlitFrame(drawables, kBehindColor));
    REQUIRE(capture.has_value());

    const glm::vec3 quarter{0.25F, 0.0F, 0.0F};
    CHECK(closeTo(pixelAt(*capture, ndcOf(kTriangleOffset - quarter, *capture)),
                  expectedBytes(kBehindColor)));
    CHECK(closeTo(pixelAt(*capture, ndcOf(kTriangleOffset + quarter, *capture)),
                  expectedBytes(unlit(kCutOutBaseColor, kTriangleOffset + quarter))));
}

TEST_CASE("The alpha cutoff moves a cut-out's edge along an alpha gradient",
          "[render][gpu][cut_out]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "cut-out test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // Each texel's alpha is the u of its centre, so that filtering between texel centres makes the
    // alpha at any u from the first centre to the last that u.
    constexpr std::size_t kTexels = 64;
    std::array<std::uint8_t, kTexels> gradient{};
    for (std::size_t index = 0; index < kTexels; ++index) {
        const double u = (static_cast<double>(index) + 0.5) / static_cast<double>(kTexels);
        gradient.at(index) = static_cast<std::uint8_t>(std::lround(u * 255.0));
    }
    const real::render::Texture texture = alphaRow(*renderer, gradient);
    const real::render::Mesh square = texturedSquare(*renderer);

    const auto fractionCovered = [&](float alphaCutoff) {
        const std::array drawables{real::render::Drawable{
            .mesh = &square,
            .material = cutOut(matte(kCutOutBaseColor, &texture), alphaCutoff),
            .transform = translation(kTriangleOffset)}};
        const auto capture = renderer->captureFrame(unlitFrame(drawables, kBehindColor));
        REQUIRE(capture.has_value());
        return coveredFraction(*capture);
    };

    // Within two texels: the wrapping sampler blends the first and last texels across the
    // square's left edge, and pixels are not texels.
    constexpr double kTwoTexels = 2.0 / static_cast<double>(kTexels);
    CHECK_THAT(fractionCovered(0.25F), Catch::Matchers::WithinAbs(0.75, kTwoTexels));
    CHECK_THAT(fractionCovered(0.75F), Catch::Matchers::WithinAbs(0.25, kTwoTexels));
}

TEST_CASE("A cut-out square's shadow has its cut shape", "[render][gpu][cut_out][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "cut-out test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Texture texture = alphaRow(*renderer, kLeftHalfClear);
    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const real::render::Mesh caster =
        texturedLevelSquare(*renderer, kUnderTheCaster + glm::vec3{0.0F, 0.5F, 0.0F}, 0.3F);
    const glm::vec3 underClearHalf = kUnderTheCaster - glm::vec3{0.15F, 0.0F, 0.0F};
    const glm::vec3 underOpaqueHalf = kUnderTheCaster + glm::vec3{0.15F, 0.0F, 0.0F};
    REQUIRE(shadowedFloorAt(underClearHalf) != litFloorAt(underClearHalf));

    SECTION("cut out") {
        const real::render::FrameCapture capture =
            captureShadowScene(*renderer, floor, caster, real::render::Shadows{},
                               cutOut(matte(kLitBaseColor, &texture), 0.5F));
        CHECK(
            closeTo(pixelAt(capture, ndcOf(underClearHalf, capture)), litFloorAt(underClearHalf)));
        CHECK(closeTo(pixelAt(capture, ndcOf(underOpaqueHalf, capture)),
                      shadowedFloorAt(underOpaqueHalf)));
    }
    SECTION("opaque, with the same texture") {
        const real::render::FrameCapture capture = captureShadowScene(
            *renderer, floor, caster, real::render::Shadows{}, matte(kLitBaseColor, &texture));
        CHECK(closeTo(pixelAt(capture, ndcOf(underClearHalf, capture)),
                      shadowedFloorAt(underClearHalf)));
        CHECK(closeTo(pixelAt(capture, ndcOf(underOpaqueHalf, capture)),
                      shadowedFloorAt(underOpaqueHalf)));
    }
}

TEST_CASE("An opaque square is drawn whole, however low its coverage is below its cutoff",
          "[render][gpu][cut_out]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "cut-out test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Texture texture = alphaRow(*renderer, kLeftHalfClear);
    const real::render::Mesh square = texturedSquare(*renderer);
    // Coverage is 0.2 on the right half and 0 on the left, both below the cutoff.
    real::render::Material material = matte({glm::vec3{kCutOutBaseColor}, 0.2F}, &texture);
    material.alphaCutoff = 0.5F;
    REQUIRE(material.alphaMode == real::render::AlphaMode::Opaque);
    const std::array drawables{real::render::Drawable{
        .mesh = &square, .material = material, .transform = translation(kTriangleOffset)}};
    const auto capture = renderer->captureFrame(unlitFrame(drawables, kBehindColor));
    REQUIRE(capture.has_value());

    for (const glm::vec3 offset : {glm::vec3{-0.25F, 0.0F, 0.0F}, glm::vec3{0.25F, 0.0F, 0.0F}}) {
        const glm::vec3 point = kTriangleOffset + offset;
        CHECK(closeTo(pixelAt(*capture, ndcOf(point, *capture)),
                      expectedBytes(unlit(kCutOutBaseColor, point))));
    }
}

namespace {

// The transparent tests (docs/adr/0030-cut-out-and-transparent-materials.md) draw surfaces that
// only give off light, with every light off and nothing tone mapped, so that each shows exactly its
// emissive luminance and blending can be checked against the formula.

// A material whose surface is black but gives off the given luminance, blended by the given
// coverage.
real::render::Material glowing(glm::vec3 emissive, float coverage) {
    real::render::Material material = matte({0.0F, 0.0F, 0.0F, coverage});
    material.emissive = emissive;
    material.alphaMode = real::render::AlphaMode::Transparent;
    return material;
}

// The same, drawn whole.
real::render::Material opaqueGlowing(glm::vec3 emissive) {
    real::render::Material material = glowing(emissive, 1.0F);
    material.alphaMode = real::render::AlphaMode::Opaque;
    return material;
}

// A frame seen by rightAngleCamera() with no directional or ambient light and nothing tone mapped,
// so that each surface shows its emissive luminance alone.
real::render::FrameDesc darkFrame(std::span<const real::render::Drawable> drawables,
                                  glm::vec4 clearColor) {
    return {.clearColor = clearColor,
            .camera = rightAngleCamera(),
            .drawables = drawables,
            .light = {.direction = {0.0F, -1.0F, 0.0F}, .illuminance = 0.0F},
            .ambient = {.sky = {0.0F, 0.0F, 0.0F}, .ground = {0.0F, 0.0F, 0.0F}},
            .toneMapper = real::render::ToneMapper::None};
}

// a × coverage + b × (1 − coverage), as an opaque colour.
glm::vec4 blended(glm::vec3 a, glm::vec3 b, float coverage) {
    return {(a * coverage) + (b * (1.0F - coverage)), 1.0F};
}

// Whether every pixel of two captures of the same size is within one step of the other's.
bool samePixels(const real::render::FrameCapture& a, const real::render::FrameCapture& b) {
    if (a.pixelSize != b.pixelSize || a.pixels.size() != b.pixels.size()) {
        return false;
    }
    for (std::size_t index = 0; index < a.pixels.size(); ++index) {
        if (std::abs(static_cast<int>(a.pixels.at(index)) - static_cast<int>(b.pixels.at(index))) >
            1) {
            return false;
        }
    }
    return true;
}

// A cube reaching halfSize metres from its local origin along each axis, each face's corners
// counterclockwise seen from outside, its normals facing out.
real::render::Mesh cube(real::render::Renderer& renderer, float halfSize) {
    // Each face's normal, and two axes along it whose cross product is the normal, so that going
    // round (−u −v), (+u −v), (+u +v), (−u +v) is counterclockwise seen from outside.
    struct Face {
        glm::vec3 normal;
        glm::vec3 u;
        glm::vec3 v;
    };
    constexpr glm::vec3 kX{1.0F, 0.0F, 0.0F};
    constexpr glm::vec3 kY{0.0F, 1.0F, 0.0F};
    constexpr glm::vec3 kZ{0.0F, 0.0F, 1.0F};
    constexpr std::array kFaces{
        Face{.normal = kX, .u = kY, .v = kZ}, Face{.normal = -kX, .u = kZ, .v = kY},
        Face{.normal = kY, .u = kZ, .v = kX}, Face{.normal = -kY, .u = kX, .v = kZ},
        Face{.normal = kZ, .u = kX, .v = kY}, Face{.normal = -kZ, .u = kY, .v = kX}};
    std::vector<real::render::Vertex> vertices;
    std::vector<std::uint32_t> indices;
    for (const Face& face : kFaces) {
        const auto first = static_cast<std::uint32_t>(vertices.size());
        for (const glm::vec2 corner : {glm::vec2{-1.0F, -1.0F}, glm::vec2{1.0F, -1.0F},
                                       glm::vec2{1.0F, 1.0F}, glm::vec2{-1.0F, 1.0F}}) {
            const glm::vec3 position =
                (face.normal + (face.u * corner.x) + (face.v * corner.y)) * halfSize;
            vertices.push_back({.position = position, .normal = face.normal, .uv = {0.0F, 0.0F}});
        }
        for (const std::uint32_t index : {0U, 1U, 2U, 0U, 2U, 3U}) {
            indices.push_back(first + index);
        }
    }
    return makeMesh(renderer, vertices, indices);
}

const glm::vec3 kGlowA{0.8F, 0.2F, 0.1F};
const glm::vec3 kGlowB{0.1F, 0.7F, 0.2F};
const glm::vec4 kClearB{0.0F, 0.2F, 0.6F, 1.0F};

} // namespace

TEST_CASE("A transparent square of coverage 0.5 shows the average of its colour and the clear "
          "colour",
          "[render][gpu][transparent]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "transparent test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh square = texturedSquare(*renderer);
    const std::array drawables{real::render::Drawable{.mesh = &square,
                                                      .material = glowing(kGlowA, 0.5F),
                                                      .transform = translation(kTriangleOffset)}};
    const auto capture = renderer->captureFrame(darkFrame(drawables, kClearB));
    REQUIRE(capture.has_value());

    CHECK(closeTo(pixelAt(*capture, ndcOf(kTriangleOffset, *capture)),
                  expectedBytes(blended(kGlowA, glm::vec3{kClearB}, 0.5F))));
    // Where it does not reach, the clear colour shows as it is.
    CHECK(closeTo(pixelAt(*capture, {0.0F, 0.9F}), expectedBytes(kClearB)));
}

TEST_CASE("Two overlapping transparent squares look the same whichever is given first",
          "[render][gpu][transparent]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "transparent test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh square = texturedSquare(*renderer);
    const real::render::Drawable nearer{.mesh = &square,
                                        .material = glowing(kGlowA, 0.5F),
                                        .transform = translation({0.0F, 0.0F, -1.0F})};
    const real::render::Drawable farther{.mesh = &square,
                                         .material = glowing(kGlowB, 0.5F),
                                         .transform = translation({0.0F, 0.0F, -2.0F})};

    const std::array nearFirst{nearer, farther};
    const auto nearFirstCapture = renderer->captureFrame(darkFrame(nearFirst, kClearB));
    REQUIRE(nearFirstCapture.has_value());
    const std::array farFirst{farther, nearer};
    const auto farFirstCapture = renderer->captureFrame(darkFrame(farFirst, kClearB));
    REQUIRE(farFirstCapture.has_value());

    CHECK(samePixels(*nearFirstCapture, *farFirstCapture));
    // The farther over the clear colour, then the nearer over both.
    const glm::vec4 behind = blended(kGlowB, glm::vec3{kClearB}, 0.5F);
    CHECK(closeTo(pixelAt(*nearFirstCapture, {0.0F, 0.0F}),
                  expectedBytes(blended(kGlowA, glm::vec3{behind}, 0.5F))));
}

TEST_CASE("A transparent square behind an opaque one is hidden by it, and in front blends over it",
          "[render][gpu][transparent]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "transparent test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh square = texturedSquare(*renderer);
    const real::render::Drawable opaque{.mesh = &square,
                                        .material = opaqueGlowing(kGlowB),
                                        .transform = translation({0.0F, 0.0F, -1.0F})};

    SECTION("behind") {
        const std::array drawables{
            real::render::Drawable{.mesh = &square,
                                   .material = glowing(kGlowA, 0.5F),
                                   .transform = translation({0.0F, 0.0F, -2.0F})},
            opaque};
        const auto capture = renderer->captureFrame(darkFrame(drawables, kClearB));
        REQUIRE(capture.has_value());
        CHECK(closeTo(pixelAt(*capture, {0.0F, 0.0F}), expectedBytes({kGlowB, 1.0F})));
    }
    SECTION("in front") {
        const std::array drawables{
            real::render::Drawable{.mesh = &square,
                                   .material = glowing(kGlowA, 0.5F),
                                   .transform = translation({0.0F, 0.0F, -0.75F})},
            opaque};
        const auto capture = renderer->captureFrame(darkFrame(drawables, kClearB));
        REQUIRE(capture.has_value());
        CHECK(
            closeTo(pixelAt(*capture, {0.0F, 0.0F}), expectedBytes(blended(kGlowA, kGlowB, 0.5F))));
    }
}

TEST_CASE("A transparent square between the light and the floor casts no shadow",
          "[render][gpu][transparent][shadows]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "transparent test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh floor = floorUnderTheCamera(*renderer);
    const real::render::Mesh caster =
        levelSquare(*renderer, kUnderTheCaster + glm::vec3{0.0F, 0.5F, 0.0F}, 0.3F);
    real::render::Material transparent = matte({glm::vec3{kLitBaseColor}, 0.5F});
    transparent.alphaMode = real::render::AlphaMode::Transparent;
    const real::render::FrameCapture capture =
        captureShadowScene(*renderer, floor, caster, real::render::Shadows{}, transparent);

    REQUIRE(shadowedFloorAt(kUnderTheCaster) != litFloorAt(kUnderTheCaster));
    CHECK(closeTo(pixelAt(capture, ndcOf(kUnderTheCaster, capture)), litFloorAt(kUnderTheCaster)));
}

TEST_CASE("A double-sided transparent cube shows its back faces through its front faces, each "
          "blended once",
          "[render][gpu][transparent][double_sided]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "transparent test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh box = cube(*renderer, 0.5F);
    const glm::mat4 ahead = translation({0.0F, 0.0F, -3.0F});
    const glm::vec3 behindIt{kClearB};

    SECTION("double-sided") {
        real::render::Material material = glowing(kGlowA, 0.5F);
        material.doubleSided = true;
        const std::array drawables{
            real::render::Drawable{.mesh = &box, .material = material, .transform = ahead}};
        const auto capture = renderer->captureFrame(darkFrame(drawables, kClearB));
        REQUIRE(capture.has_value());
        // The back face over the clear colour, then the front face over both.
        const glm::vec4 backFace = blended(kGlowA, behindIt, 0.5F);
        CHECK(closeTo(pixelAt(*capture, {0.0F, 0.0F}),
                      expectedBytes(blended(kGlowA, glm::vec3{backFace}, 0.5F))));
    }
    SECTION("single-sided") {
        const std::array drawables{real::render::Drawable{
            .mesh = &box, .material = glowing(kGlowA, 0.5F), .transform = ahead}};
        const auto capture = renderer->captureFrame(darkFrame(drawables, kClearB));
        REQUIRE(capture.has_value());
        CHECK(closeTo(pixelAt(*capture, {0.0F, 0.0F}),
                      expectedBytes(blended(kGlowA, behindIt, 0.5F))));
    }
}

// Picking (docs/adr/0031-editing-scenes.md): a frame given a pixel draws every drawable's object
// ID, and a later frame reports the one at that pixel.

namespace {

// The pixel that a world-space point lands in, seen by rightAngleCamera() in a window of the given
// pixel size, as pixelAt() finds it in a capture.
glm::ivec2 pixelSeeing(glm::vec3 world, glm::ivec2 pixelSize) {
    const real::render::FrameCapture shape{.pixelSize = pixelSize, .pixels = {}, .report = {}};
    const glm::vec2 ndc = ndcOf(world, shape);
    const glm::vec2 fraction{(ndc.x + 1.0F) / 2.0F, (1.0F - ndc.y) / 2.0F};
    return glm::ivec2{glm::vec2{pixelSize} * fraction};
}

// What picking the pixel in the frame answers. Renders the frame with the pixel to pick, then the
// same frame without it until the answer comes, which it must within two more frames, one for each
// frame in flight.
std::uint32_t picked(real::render::Renderer& renderer, real::render::FrameDesc frame,
                     glm::ivec2 pixel) {
    frame.pick = pixel;
    const auto asked = renderer.renderFrame(frame);
    REQUIRE(asked.has_value());
    CHECK_FALSE(asked->pickedObject.has_value());
    frame.pick = std::nullopt;
    std::optional<std::uint32_t> answer;
    for (int later = 0; later < 2 && !answer; ++later) {
        const auto report = renderer.renderFrame(frame);
        REQUIRE(report.has_value());
        answer = report->pickedObject;
    }
    REQUIRE(answer.has_value());
    return answer.value_or(0);
}

} // namespace

TEST_CASE("Picking gives the nearer of two overlapping drawables' object ID, whatever their "
          "order, and 0 where none is drawn",
          "[render][gpu][picking]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "picking test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // As in the depth test: a small square in front of a larger one, the far one showing only
    // around the near one's edges.
    constexpr std::uint32_t kNearId = 7;
    constexpr std::uint32_t kFarId = 9;
    const real::render::Mesh square = smallSquare(*renderer);
    const glm::vec3 nearCentre{0.0F, 0.0F, -1.0F};
    const glm::vec3 farCentre{0.0F, 0.0F, -2.0F};
    real::render::Drawable nearDrawable =
        drawableOf(square, {1.0F, 0.0F, 0.0F, 1.0F}, translation(nearCentre));
    nearDrawable.objectId = kNearId;
    real::render::Drawable farDrawable =
        drawableOf(square, {0.0F, 1.0F, 0.0F, 1.0F},
                   glm::scale(translation(farCentre), glm::vec3{5.0F, 5.0F, 1.0F}));
    farDrawable.objectId = kFarId;
    const glm::vec3 farOnly{0.3F, 0.0F, -2.0F};
    // Up and to the left, where neither square reaches.
    const glm::vec3 empty{-1.5F, 1.5F, -2.0F};
    const glm::ivec2 pixelSize = window->pixelSize();

    for (const bool nearFirst : {true, false}) {
        CAPTURE(nearFirst);
        const std::array drawables = nearFirst ? std::array{nearDrawable, farDrawable}
                                               : std::array{farDrawable, nearDrawable};
        const real::render::FrameDesc frame = unlitFrame(drawables);

        CHECK(picked(*renderer, frame, pixelSeeing(nearCentre, pixelSize)) == kNearId);
        CHECK(picked(*renderer, frame, pixelSeeing(farOnly, pixelSize)) == kFarId);
        CHECK(picked(*renderer, frame, pixelSeeing(empty, pixelSize)) == 0);
    }
}

TEST_CASE("Picking through a cut-out's hole gives what lies behind it", "[render][gpu][picking]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "picking test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    // The cut-out square's left half is clear; a larger opaque square stands behind all of it.
    constexpr std::uint32_t kCutOutId = 3;
    constexpr std::uint32_t kBehindId = 4;
    const real::render::Texture texture = alphaRow(*renderer, kLeftHalfClear);
    const real::render::Mesh cutOutSquare = texturedSquare(*renderer);
    const real::render::Mesh behindSquare = smallSquare(*renderer);
    const real::render::Drawable cutOutDrawable{.mesh = &cutOutSquare,
                                                .material =
                                                    cutOut(matte(kCutOutBaseColor, &texture), 0.5F),
                                                .transform = translation(kTriangleOffset),
                                                .objectId = kCutOutId};
    const real::render::Drawable behindDrawable{
        .mesh = &behindSquare,
        .material = matte(kBehindColor),
        .transform = glm::scale(translation({0.0F, 0.0F, -2.0F}), glm::vec3{20.0F, 20.0F, 1.0F}),
        .objectId = kBehindId};
    const glm::vec3 quarter{0.25F, 0.0F, 0.0F};
    const glm::ivec2 throughHole = pixelSeeing(kTriangleOffset - quarter, window->pixelSize());
    const glm::ivec2 onCutOut = pixelSeeing(kTriangleOffset + quarter, window->pixelSize());

    SECTION("another drawable behind the hole") {
        const std::array drawables{cutOutDrawable, behindDrawable};
        CHECK(picked(*renderer, unlitFrame(drawables), throughHole) == kBehindId);
        CHECK(picked(*renderer, unlitFrame(drawables), onCutOut) == kCutOutId);
    }
    SECTION("nothing behind the hole") {
        const std::array drawables{cutOutDrawable};
        CHECK(picked(*renderer, unlitFrame(drawables), throughHole) == 0);
        CHECK(picked(*renderer, unlitFrame(drawables), onCutOut) == kCutOutId);
    }
}

TEST_CASE("Picking gives a transparent drawable in front, however low its coverage",
          "[render][gpu][picking]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "picking test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    constexpr std::uint32_t kTransparentId = 5;
    constexpr std::uint32_t kOpaqueId = 6;
    const real::render::Mesh square = texturedSquare(*renderer);
    const std::array drawables{real::render::Drawable{.mesh = &square,
                                                      .material = glowing(kGlowA, 0.1F),
                                                      .transform = translation(kTriangleOffset),
                                                      .objectId = kTransparentId},
                               real::render::Drawable{.mesh = &square,
                                                      .material = opaqueGlowing(kGlowB),
                                                      .transform = translation({0.0F, 0.0F, -2.0F}),
                                                      .objectId = kOpaqueId}};

    CHECK(picked(*renderer, darkFrame(drawables, kClearB),
                 pixelSeeing(kTriangleOffset, window->pixelSize())) == kTransparentId);
}

TEST_CASE("Only a frame given a pixel to pick reports a pick, and a pixel outside the window "
          "picks 0",
          "[render][gpu][picking]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow({.title = "picking test", .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh square = smallSquare(*renderer);
    real::render::Drawable drawable =
        drawableOf(square, {1.0F, 0.0F, 0.0F, 1.0F}, translation({0.0F, 0.0F, -1.0F}));
    drawable.objectId = 1;
    const std::array drawables{drawable};
    const real::render::FrameDesc frame = unlitFrame(drawables);

    for (int index = 0; index < 4; ++index) {
        const auto report = renderer->renderFrame(frame);
        REQUIRE(report.has_value());
        CHECK_FALSE(report->pickedObject.has_value());
    }
    const glm::ivec2 pixelSize = window->pixelSize();
    CHECK(picked(*renderer, frame, {-1, 0}) == 0);
    CHECK(picked(*renderer, frame, {0, pixelSize.y}) == 0);
    CHECK(picked(*renderer, frame, pixelSize / 2) == 1);
}

// The selection outline (docs/adr/0031-editing-scenes.md): pixels near a selected drawable's
// silhouette, but outside it, are replaced by the outline colour, over whatever hides the drawable.

namespace {

// The bytes of the pixel at a column and row from the capture's top left.
glm::ivec4 pixelAtColumnRow(const real::render::FrameCapture& capture, int column, int row) {
    const std::size_t offset =
        ((static_cast<std::size_t>(row) * static_cast<std::size_t>(capture.pixelSize.x)) +
         static_cast<std::size_t>(column)) *
        4;
    return glm::ivec4{capture.pixels.at(offset), capture.pixels.at(offset + 1),
                      capture.pixels.at(offset + 2), capture.pixels.at(offset + 3)};
}

// Which pixels of the capture show something other than the background colour, row by row from
// the top: those a drawable drawn alone over that background covers.
std::vector<bool> coveredPixels(const real::render::FrameCapture& capture, glm::vec4 background) {
    const glm::ivec4 backgroundBytes = expectedBytes(background);
    std::vector<bool> covered;
    covered.reserve(static_cast<std::size_t>(capture.pixelSize.x) *
                    static_cast<std::size_t>(capture.pixelSize.y));
    for (int row = 0; row < capture.pixelSize.y; ++row) {
        for (int column = 0; column < capture.pixelSize.x; ++column) {
            covered.push_back(!closeTo(pixelAtColumnRow(capture, column, row), backgroundBytes));
        }
    }
    return covered;
}

// Whether a pixel not in the mask lies within the outline's width of one that is, measured between
// pixel centres, as the outline pass measures it.
bool nearMask(const std::vector<bool>& mask, glm::ivec2 size, int column, int row) {
    constexpr int kWidth = real::render::kSelectionOutlineWidth;
    for (int dy = -kWidth; dy <= kWidth; ++dy) {
        for (int dx = -kWidth; dx <= kWidth; ++dx) {
            const int x = column + dx;
            const int y = row + dy;
            if ((dx * dx) + (dy * dy) <= kWidth * kWidth && x >= 0 && y >= 0 && x < size.x &&
                y < size.y &&
                mask.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(size.x)) +
                        static_cast<std::size_t>(x))) {
                return true;
            }
        }
    }
    return false;
}

// How the outlined capture differs from the same frame without a selection, given the pixels the
// selected drawables cover: pixels near the mask but outside it are counted as outlined if they
// show the outline colour and as wrong otherwise; every other pixel is counted as wrong if it
// differs from the frame without a selection.
struct OutlineCheck {
    int outlined = 0;
    int wrong = 0;
};

OutlineCheck checkOutline(const std::vector<bool>& mask, const real::render::FrameCapture& plain,
                          const real::render::FrameCapture& outlined) {
    REQUIRE(plain.pixelSize == outlined.pixelSize);
    const glm::ivec4 outlineBytes =
        expectedBytes(glm::vec4{real::render::kSelectionOutlineColor, 1.0F});
    OutlineCheck check;
    for (int row = 0; row < plain.pixelSize.y; ++row) {
        for (int column = 0; column < plain.pixelSize.x; ++column) {
            const bool inMask = mask.at(
                (static_cast<std::size_t>(row) * static_cast<std::size_t>(plain.pixelSize.x)) +
                static_cast<std::size_t>(column));
            const glm::ivec4 actual = pixelAtColumnRow(outlined, column, row);
            if (!inMask && nearMask(mask, plain.pixelSize, column, row)) {
                if (closeTo(actual, outlineBytes)) {
                    ++check.outlined;
                } else {
                    ++check.wrong;
                }
            } else if (!closeTo(actual, pixelAtColumnRow(plain, column, row))) {
                ++check.wrong;
            }
        }
    }
    return check;
}

// Small, since the checks above look at every pixel.
constexpr glm::ivec2 kOutlineTestWindowSize{320, 180};

real::render::Drawable selected(real::render::Drawable drawable) {
    drawable.selected = true;
    return drawable;
}

} // namespace

TEST_CASE("A selected square is outlined around its edge, not inside or far from it, and an "
          "unselected one is not",
          "[render][gpu][selection]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow(
        {.title = "outline test", .windowSize = kOutlineTestWindowSize, .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh square = smallSquare(*renderer);
    const real::render::Drawable drawable =
        drawableOf(square, {0.2F, 0.6F, 0.2F, 1.0F}, translation({0.0F, 0.0F, -1.0F}));
    const std::array plainDrawables{drawable};
    const std::array selectedDrawables{selected(drawable)};

    const auto plain = renderer->captureFrame(unlitFrame(plainDrawables, kBehindColor));
    REQUIRE(plain.has_value());
    const auto outlined = renderer->captureFrame(unlitFrame(selectedDrawables, kBehindColor));
    REQUIRE(outlined.has_value());

    const OutlineCheck check = checkOutline(coveredPixels(*plain, kBehindColor), *plain, *outlined);
    CHECK(check.wrong == 0);
    // A ring as wide as the outline around a square about 18 pixels across.
    CHECK(check.outlined > 100);

    // Drawn again unselected, the outline is gone.
    const auto plainAgain = renderer->captureFrame(unlitFrame(plainDrawables, kBehindColor));
    REQUIRE(plainAgain.has_value());
    CHECK(samePixels(*plainAgain, *plain));
}

TEST_CASE("A selected square's outline shows over an unselected square that hides it",
          "[render][gpu][selection]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow(
        {.title = "outline test", .windowSize = kOutlineTestWindowSize, .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Mesh square = smallSquare(*renderer);
    const real::render::Drawable hidden =
        drawableOf(square, {0.2F, 0.6F, 0.2F, 1.0F}, translation({0.0F, 0.0F, -2.0F}));
    const real::render::Drawable inFront =
        drawableOf(square, {0.6F, 0.2F, 0.2F, 1.0F},
                   glm::scale(translation({0.0F, 0.0F, -1.0F}), glm::vec3{5.0F, 5.0F, 1.0F}));

    const std::array hiddenAlone{hidden};
    const auto alone = renderer->captureFrame(unlitFrame(hiddenAlone, kBehindColor));
    REQUIRE(alone.has_value());
    const std::array plainDrawables{hidden, inFront};
    const auto plain = renderer->captureFrame(unlitFrame(plainDrawables, kBehindColor));
    REQUIRE(plain.has_value());
    const std::array selectedDrawables{selected(hidden), inFront};
    const auto outlined = renderer->captureFrame(unlitFrame(selectedDrawables, kBehindColor));
    REQUIRE(outlined.has_value());

    const OutlineCheck check = checkOutline(coveredPixels(*alone, kBehindColor), *plain, *outlined);
    CHECK(check.wrong == 0);
    CHECK(check.outlined > 0);
}

TEST_CASE("A selected cut-out's outline follows its cut shape", "[render][gpu][selection]") {
    auto platform = real::platform::Platform::create();
    REQUIRE(platform.has_value());
    const auto window = platform->createWindow(
        {.title = "outline test", .windowSize = kOutlineTestWindowSize, .hidden = true});
    REQUIRE(window.has_value());
    auto renderer = real::render::Renderer::create(*window);
    REQUIRE(renderer.has_value());

    const real::render::Texture texture = alphaRow(*renderer, kLeftHalfClear);
    const real::render::Mesh square = texturedSquare(*renderer);
    const real::render::Drawable drawable{.mesh = &square,
                                          .material =
                                              cutOut(matte(kCutOutBaseColor, &texture), 0.5F),
                                          .transform = translation(kTriangleOffset)};
    const std::array plainDrawables{drawable};
    const std::array selectedDrawables{selected(drawable)};

    const auto plain = renderer->captureFrame(unlitFrame(plainDrawables, kBehindColor));
    REQUIRE(plain.has_value());
    const auto outlined = renderer->captureFrame(unlitFrame(selectedDrawables, kBehindColor));
    REQUIRE(outlined.has_value());

    const OutlineCheck check = checkOutline(coveredPixels(*plain, kBehindColor), *plain, *outlined);
    CHECK(check.wrong == 0);
    CHECK(check.outlined > 0);
    // Just left of the square's middle, in its hole, the outline runs along the cut; at its left
    // edge, which is cut away, there is none.
    const glm::ivec4 outlineBytes =
        expectedBytes(glm::vec4{real::render::kSelectionOutlineColor, 1.0F});
    const glm::ivec2 middle = pixelSeeing(kTriangleOffset, outlined->pixelSize);
    CHECK(closeTo(pixelAtColumnRow(*outlined, middle.x - 1, middle.y), outlineBytes));
    const glm::ivec2 leftEdge =
        pixelSeeing(kTriangleOffset - glm::vec3{0.5F, 0.0F, 0.0F}, outlined->pixelSize);
    CHECK(closeTo(pixelAtColumnRow(*outlined, leftEdge.x - 1, leftEdge.y),
                  expectedBytes(kBehindColor)));
}
