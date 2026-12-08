#include "real/editor/light_direction.hpp"
#include "real/editor/lighting.hpp"
#include "real/render/camera.hpp"
#include "real/render/renderer.hpp"
#include "real/scene/lighting.hpp"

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

TEST_CASE("The scene's lights become the frame's directional and ambient light",
          "[editor][lighting]") {
    const real::scene::DirectionalLight sceneLight{.elevation = kPi / 6.0F,
                                                   .azimuth = kPi / 3.0F,
                                                   .color = {1.0F, 0.8F, 0.6F},
                                                   .illuminance = 50'000.0F};
    const real::scene::AmbientLight sceneAmbient{.skyColor = {0.5F, 0.75F, 1.0F},
                                                 .skyLuminance = 4'000.0F,
                                                 .groundColor = {1.0F, 1.0F, 0.5F},
                                                 .groundLuminance = 200.0F};

    const real::render::DirectionalLight light = real::editor::directionalLight(sceneLight);
    requireNear(light.direction, real::editor::lightDirection(kPi / 6.0F, kPi / 3.0F));
    CHECK(light.color == sceneLight.color);
    CHECK(light.illuminance == sceneLight.illuminance);

    const real::render::AmbientLight ambient = real::editor::ambientLight(sceneAmbient);
    requireNear(ambient.sky, {2'000.0F, 3'000.0F, 4'000.0F});
    requireNear(ambient.ground, {200.0F, 200.0F, 100.0F});
}

TEST_CASE("A preset sets the light in radians, gives back its ambient light and sets the exposure",
          "[editor][lighting]") {
    for (const real::editor::LightingPreset& preset : real::editor::lightingPresets()) {
        real::scene::Lighting lighting;
        real::editor::applyPreset(preset, lighting);

        requireNear(lighting.light.elevation, preset.elevationDegrees * kPi / 180.0F);
        requireNear(lighting.light.azimuth, preset.azimuthDegrees * kPi / 180.0F);
        CHECK(lighting.light.color == preset.color);
        CHECK(lighting.light.illuminance == preset.illuminance);
        const real::render::AmbientLight ambient = real::editor::ambientLight(lighting.ambient);
        requireNear(ambient.sky, preset.ambient.sky);
        requireNear(ambient.ground, preset.ambient.ground);
        CHECK(lighting.ev100 == preset.ev100);
    }
}

TEST_CASE("A preset leaves the environment as it was", "[editor][lighting]") {
    real::scene::Lighting lighting;
    lighting.environment = {.panorama = "studio.hdr",
                            .yaw = 1.0F,
                            .shown = false,
                            .illuminance = 2'000.0F,
                            .luminanceCeiling = 3.0F};
    const real::scene::Environment before = lighting.environment;

    real::editor::applyPreset(real::editor::lightingPresets().back(), lighting);

    CHECK(lighting.environment == before);
}

TEST_CASE("Noon has the renderer's default light and exposure", "[editor][lighting]") {
    const std::span<const real::editor::LightingPreset> presets = real::editor::lightingPresets();
    REQUIRE(presets.size() == 3);
    const real::editor::LightingPreset& noon = presets.front();
    CHECK(std::string_view{noon.name} == "Noon");
    CHECK(noon.color == real::render::DirectionalLight{}.color);
    CHECK(noon.illuminance == real::render::DirectionalLight{}.illuminance);
    CHECK(noon.ambient.sky == real::render::AmbientLight{}.sky);
    CHECK(noon.ambient.ground == real::render::AmbientLight{}.ground);
    CHECK(noon.ev100 == real::render::Camera{}.ev100);
}

TEST_CASE("A scene's default lighting is noon, with no environment", "[editor][lighting]") {
    // Nothing of the defaults, so that the preset must set all of it.
    real::scene::Lighting noon{.light = {.elevation = 0.0F,
                                         .azimuth = 0.0F,
                                         .color = {0.0F, 0.0F, 0.0F},
                                         .illuminance = 0.0F},
                               .ambient = {.skyColor = {0.0F, 0.0F, 0.0F},
                                           .skyLuminance = 0.0F,
                                           .groundColor = {0.0F, 0.0F, 0.0F},
                                           .groundLuminance = 0.0F},
                               .environment = {},
                               .ev100 = 0.0F};
    real::editor::applyPreset(real::editor::lightingPresets().front(), noon);

    CHECK(noon == real::scene::Lighting{});
}
