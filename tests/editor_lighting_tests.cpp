#include "real/editor/light_direction.hpp"
#include "real/editor/lighting.hpp"
#include "real/render/camera.hpp"
#include "real/render/renderer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/vec3.hpp>

#include <numbers>
#include <span>
#include <string_view>

namespace {

constexpr double kTolerance = 1e-4;
constexpr float kPi = std::numbers::pi_v<float>;

void requireNear(float actual, float expected) {
    REQUIRE_THAT(static_cast<double>(actual),
                 Catch::Matchers::WithinRel(static_cast<double>(expected), kTolerance) ||
                     Catch::Matchers::WithinAbs(static_cast<double>(expected), kTolerance));
}

void requireNear(const glm::vec3& actual, const glm::vec3& expected) {
    requireNear(actual.x, expected.x);
    requireNear(actual.y, expected.y);
    requireNear(actual.z, expected.z);
}

} // namespace

TEST_CASE("A colour splits into a tint whose brightest channel is 1 and that channel as strength",
          "[editor][lighting]") {
    const real::editor::TintedStrength split = real::editor::splitStrength({2.0F, 1.0F, 0.5F});

    requireNear(split.tint, {1.0F, 0.5F, 0.25F});
    requireNear(split.strength, 2.0F);
}

TEST_CASE("Black splits into a white tint with no strength", "[editor][lighting]") {
    const real::editor::TintedStrength split = real::editor::splitStrength({0.0F, 0.0F, 0.0F});

    CHECK(split.tint == glm::vec3{1.0F, 1.0F, 1.0F});
    CHECK(split.strength == 0.0F);
}

TEST_CASE("The lighting becomes the frame's directional and ambient light", "[editor][lighting]") {
    const real::editor::Lighting lighting{
        .elevation = kPi / 6.0F,
        .azimuth = kPi / 3.0F,
        .color = {1.0F, 0.8F, 0.6F},
        .illuminance = 50'000.0F,
        .sky = {.tint = {0.5F, 0.75F, 1.0F}, .strength = 4'000.0F},
        .ground = {.tint = {1.0F, 1.0F, 0.5F}, .strength = 200.0F}};

    const real::render::DirectionalLight light = real::editor::directionalLight(lighting);
    requireNear(light.direction, real::editor::lightDirection(kPi / 6.0F, kPi / 3.0F));
    CHECK(light.color == lighting.color);
    CHECK(light.illuminance == lighting.illuminance);

    const real::render::AmbientLight ambient = real::editor::ambientLight(lighting);
    requireNear(ambient.sky, {2'000.0F, 3'000.0F, 4'000.0F});
    requireNear(ambient.ground, {200.0F, 200.0F, 100.0F});
}

TEST_CASE("A preset's lighting has its angles in radians and gives back its ambient light",
          "[editor][lighting]") {
    for (const real::editor::LightingPreset& preset : real::editor::lightingPresets()) {
        const real::editor::Lighting lighting = real::editor::lightingOf(preset);

        requireNear(lighting.elevation, preset.elevationDegrees * kPi / 180.0F);
        requireNear(lighting.azimuth, preset.azimuthDegrees * kPi / 180.0F);
        CHECK(lighting.color == preset.color);
        CHECK(lighting.illuminance == preset.illuminance);
        const real::render::AmbientLight ambient = real::editor::ambientLight(lighting);
        requireNear(ambient.sky, preset.ambient.sky);
        requireNear(ambient.ground, preset.ambient.ground);
    }
}

TEST_CASE("The default lighting is noon, with the renderer's default light and exposure",
          "[editor][lighting]") {
    const std::span<const real::editor::LightingPreset> presets = real::editor::lightingPresets();
    REQUIRE(presets.size() == 3);
    const real::editor::LightingPreset& noon = presets.front();
    CHECK(std::string_view{noon.name} == "Noon");
    CHECK(noon.color == real::render::DirectionalLight{}.color);
    CHECK(noon.illuminance == real::render::DirectionalLight{}.illuminance);
    CHECK(noon.ambient.sky == real::render::AmbientLight{}.sky);
    CHECK(noon.ambient.ground == real::render::AmbientLight{}.ground);
    CHECK(noon.ev100 == real::render::Camera{}.ev100);

    const real::editor::Lighting lighting = real::editor::defaultLighting();
    const real::editor::Lighting expected = real::editor::lightingOf(noon);
    CHECK(lighting.elevation == expected.elevation);
    CHECK(lighting.azimuth == expected.azimuth);
    CHECK(lighting.illuminance == expected.illuminance);
}
