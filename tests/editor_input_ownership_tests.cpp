#include "real/editor/input_ownership.hpp"

#include <catch2/catch_test_macros.hpp>

using real::editor::arbitrateInput;
using real::editor::InputOwnershipFacts;

TEST_CASE("Input ownership: flying starts on a press of the fly button over the scene",
          "[editor][input_ownership]") {
    const auto ownership = arbitrateInput({.flyButtonPressed = true, .flyButtonHeld = true});

    CHECK(ownership.flying);
    CHECK_FALSE(ownership.shortcuts);
}

TEST_CASE("Input ownership: a press of the fly button over a panel is left to the panel",
          "[editor][input_ownership]") {
    const auto ownership =
        arbitrateInput({.flyButtonPressed = true, .flyButtonHeld = true, .toolUiWantsMouse = true});

    CHECK_FALSE(ownership.flying);
    CHECK(ownership.shortcuts);
}

TEST_CASE("Input ownership: holding the fly button does not start flying without a press",
          "[editor][input_ownership]") {
    // Such as after a right click that began over a panel and moved to the scene, or after the
    // window lost focus and mouse capture ended while the button was held.
    const auto ownership = arbitrateInput({.flyButtonHeld = true});

    CHECK_FALSE(ownership.flying);
    CHECK(ownership.shortcuts);
}

TEST_CASE("Input ownership: a tap of the fly button between two frames does not start flying",
          "[editor][input_ownership]") {
    // Pressed and released since the previous frame, so it is no longer held.
    const auto ownership = arbitrateInput({.flyButtonPressed = true});

    CHECK_FALSE(ownership.flying);
}

TEST_CASE("Input ownership: flying goes on while the fly button is held",
          "[editor][input_ownership]") {
    SECTION("away from the tool UI") {
        const auto ownership = arbitrateInput({.flying = true, .flyButtonHeld = true});

        CHECK(ownership.flying);
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("whatever the tool UI wants") {
        const auto ownership = arbitrateInput({.flying = true,
                                               .flyButtonHeld = true,
                                               .toolUiWantsMouse = true,
                                               .toolUiWantsKeyboard = true});

        CHECK(ownership.flying);
        CHECK_FALSE(ownership.shortcuts);
    }
}

TEST_CASE("Input ownership: flying stops when the fly button is no longer held",
          "[editor][input_ownership]") {
    SECTION("released") {
        const auto ownership = arbitrateInput({.flying = true});

        CHECK_FALSE(ownership.flying);
        // The keys of the frame it stops in were pressed while the fly camera owned the keyboard.
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("released and pressed again between two frames") {
        const auto ownership = arbitrateInput({.flying = true, .flyButtonPressed = true});

        CHECK_FALSE(ownership.flying);
    }
}

TEST_CASE("Input ownership: shortcuts apply only while the tool UI does not want the keyboard",
          "[editor][input_ownership]") {
    CHECK(arbitrateInput({}).shortcuts);
    CHECK(arbitrateInput({.toolUiWantsMouse = true}).shortcuts);
    CHECK_FALSE(arbitrateInput({.toolUiWantsKeyboard = true}).shortcuts);
}

TEST_CASE("Input ownership: nothing starts flying while the fly button is up",
          "[editor][input_ownership]") {
    for (const bool wantsMouse : {false, true}) {
        for (const bool wantsKeyboard : {false, true}) {
            const InputOwnershipFacts facts{.toolUiWantsMouse = wantsMouse,
                                            .toolUiWantsKeyboard = wantsKeyboard};
            CHECK_FALSE(arbitrateInput(facts).flying);
        }
    }
}
