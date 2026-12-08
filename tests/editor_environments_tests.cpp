#include "real/editor/environments.hpp"
#include "real/render/renderer.hpp"
#include "real/scene/lighting.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <optional>
#include <string>

// Making environments, and so choosing one that was made or making one again at another
// brightness, needs a GPU; those paths are run by the sandbox tests.

TEST_CASE("An environment is made as bright as the renderer makes one by default",
          "[editor][environments]") {
    const real::editor::EnvironmentBrightness brightness;
    CHECK(brightness.illuminance == real::render::EnvironmentDesc{}.illuminance);
    CHECK(brightness.luminanceCeiling == real::render::EnvironmentDesc{}.luminanceCeiling);
}

TEST_CASE("The scene's default environment is as bright as the renderer makes one by default",
          "[editor][environments]") {
    CHECK(real::editor::brightnessOf(real::scene::Environment{}) ==
          real::editor::EnvironmentBrightness{});
}

TEST_CASE("A scene's brightness is its environment's illuminance and luminance ceiling",
          "[editor][environments]") {
    real::scene::Environment environment;
    environment.illuminance = 2'000.0F;
    environment.luminanceCeiling = 30.0F;

    const real::editor::EnvironmentBrightness brightness = real::editor::brightnessOf(environment);

    CHECK(brightness.illuminance == 2'000.0F);
    CHECK(brightness.luminanceCeiling == 30.0F);
}

TEST_CASE("A choice is found by its panorama's file name", "[editor][environments]") {
    for (std::size_t choice = 0; choice < real::editor::kEnvironmentChoices.size(); ++choice) {
        CHECK(real::editor::environmentChoice(real::editor::kEnvironmentChoices.at(choice).file) ==
              choice);
    }
    CHECK_FALSE(real::editor::environmentChoice("not_offered.hdr").has_value());
    CHECK_FALSE(real::editor::environmentChoice("").has_value());
}

TEST_CASE("With no environment made, the default environment has none", "[editor][environments]") {
    const real::editor::Environments environments;

    const real::scene::Environment environment = real::editor::defaultEnvironment(environments);

    CHECK(environment == real::scene::Environment{});
    CHECK(real::editor::chosenEnvironment(environments, environment) == nullptr);
}

TEST_CASE("A panorama whose environment could not be made, or that is not offered, gives none",
          "[editor][environments]") {
    const real::editor::Environments environments;
    for (const real::editor::EnvironmentChoice& choice : real::editor::kEnvironmentChoices) {
        real::scene::Environment environment;
        environment.panorama = std::string{choice.file};
        CHECK(real::editor::chosenEnvironment(environments, environment) == nullptr);
    }
    real::scene::Environment notOffered;
    notOffered.panorama = "not_offered.hdr";
    CHECK(real::editor::chosenEnvironment(environments, notOffered) == nullptr);
}

TEST_CASE("A panorama the editor does not offer is dropped with a message",
          "[editor][environments]") {
    real::scene::Environment environment;
    environment.panorama = "not_offered.hdr";
    environment.yaw = 1.0F;

    const std::optional<std::string> message = real::editor::dropUnofferedPanorama(environment);

    CHECK(message.value_or("").contains("not_offered.hdr"));
    CHECK_FALSE(environment.panorama.has_value());
    CHECK(environment.yaw == 1.0F);
}

TEST_CASE("An offered panorama, or none, is kept without a message", "[editor][environments]") {
    real::scene::Environment none;
    CHECK_FALSE(real::editor::dropUnofferedPanorama(none).has_value());
    CHECK(none == real::scene::Environment{});

    for (const real::editor::EnvironmentChoice& choice : real::editor::kEnvironmentChoices) {
        real::scene::Environment offered;
        offered.panorama = std::string(choice.file);
        CHECK_FALSE(real::editor::dropUnofferedPanorama(offered).has_value());
        CHECK(offered.panorama == std::string(choice.file));
    }
}
