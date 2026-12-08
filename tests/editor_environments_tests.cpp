#include "real/editor/environments.hpp"
#include "real/render/renderer.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>

// Making environments, and so choosing one that was made or making one again at another
// brightness, needs a GPU; those paths are run by the sandbox tests.

TEST_CASE("An environment is made as bright as the renderer makes one by default",
          "[editor][environments]") {
    const real::editor::EnvironmentBrightness brightness;
    CHECK(brightness.illuminance == real::render::EnvironmentDesc{}.illuminance);
    CHECK(brightness.luminanceCeiling == real::render::EnvironmentDesc{}.luminanceCeiling);
}

TEST_CASE("With no environment made, none is chosen", "[editor][environments]") {
    const real::editor::Environments environments;

    const real::editor::EnvironmentSettings settings =
        real::editor::defaultEnvironmentSettings(environments);

    CHECK_FALSE(settings.choice.has_value());
    CHECK(settings.shown);
    CHECK(settings.yaw == 0.0F);
    CHECK(settings.brightness == real::editor::EnvironmentBrightness{});
    CHECK(settings.editedBrightness == real::editor::EnvironmentBrightness{});
    CHECK(real::editor::chosenEnvironment(environments, settings) == nullptr);
}

TEST_CASE("A choice whose environment could not be made gives no environment",
          "[editor][environments]") {
    const real::editor::Environments environments;
    for (std::size_t choice = 0; choice < real::editor::kEnvironmentChoices.size(); ++choice) {
        real::editor::EnvironmentSettings settings;
        settings.choice = choice;
        CHECK(real::editor::chosenEnvironment(environments, settings) == nullptr);
    }
}
