#include "real/editor/input_ownership.hpp"

#include <catch2/catch_test_macros.hpp>

using real::editor::arbitrateInput;
using real::editor::CameraDrag;
using real::editor::InputOwnershipFacts;

TEST_CASE("Input ownership: flying starts on a press of the fly button over the scene",
          "[editor][input_ownership]") {
    const auto ownership = arbitrateInput({.flyButtonPressed = true, .flyButtonHeld = true});

    CHECK(ownership.drag == CameraDrag::Fly);
    CHECK_FALSE(ownership.shortcuts);
}

TEST_CASE("Input ownership: the orbit modifier makes no difference to the fly button",
          "[editor][input_ownership]") {
    const auto ownership = arbitrateInput(
        {.flyButtonPressed = true, .flyButtonHeld = true, .orbitModifierHeld = true});

    CHECK(ownership.drag == CameraDrag::Fly);
}

TEST_CASE("Input ownership: orbiting starts on a press of the orbit button with its modifier",
          "[editor][input_ownership]") {
    SECTION("over the scene") {
        const auto ownership = arbitrateInput(
            {.orbitButtonPressed = true, .orbitButtonHeld = true, .orbitModifierHeld = true});

        CHECK(ownership.drag == CameraDrag::Orbit);
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("but not without the modifier") {
        const auto ownership =
            arbitrateInput({.orbitButtonPressed = true, .orbitButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::None);
        CHECK(ownership.shortcuts);
    }
    SECTION("nor by holding the modifier after the button was pressed") {
        const auto ownership = arbitrateInput({.orbitButtonHeld = true, .orbitModifierHeld = true});

        CHECK(ownership.drag == CameraDrag::None);
    }
}

TEST_CASE("Input ownership: a press of a drag button over a panel is left to the panel",
          "[editor][input_ownership]") {
    SECTION("the fly button") {
        const auto ownership = arbitrateInput(
            {.flyButtonPressed = true, .flyButtonHeld = true, .toolUiWantsMouse = true});

        CHECK(ownership.drag == CameraDrag::None);
        CHECK(ownership.shortcuts);
    }
    SECTION("the orbit button") {
        const auto ownership = arbitrateInput({.orbitButtonPressed = true,
                                               .orbitButtonHeld = true,
                                               .orbitModifierHeld = true,
                                               .toolUiWantsMouse = true});

        CHECK(ownership.drag == CameraDrag::None);
        CHECK(ownership.shortcuts);
    }
}

TEST_CASE("Input ownership: holding a drag button does not start a drag without a press",
          "[editor][input_ownership]") {
    // Such as after a click that began over a panel and moved to the scene, or after the window
    // lost focus and mouse capture ended while the button was held.
    CHECK(arbitrateInput({.flyButtonHeld = true}).drag == CameraDrag::None);
    CHECK(arbitrateInput({.orbitButtonHeld = true, .orbitModifierHeld = true}).drag ==
          CameraDrag::None);
}

TEST_CASE("Input ownership: a tap of a drag button between two frames does not start a drag",
          "[editor][input_ownership]") {
    // Pressed and released since the previous frame, so it is no longer held.
    CHECK(arbitrateInput({.flyButtonPressed = true}).drag == CameraDrag::None);
    CHECK(arbitrateInput({.orbitButtonPressed = true, .orbitModifierHeld = true}).drag ==
          CameraDrag::None);
}

TEST_CASE("Input ownership: flying wins when both drag buttons are pressed in one frame",
          "[editor][input_ownership]") {
    const auto ownership = arbitrateInput({.flyButtonPressed = true,
                                           .flyButtonHeld = true,
                                           .orbitButtonPressed = true,
                                           .orbitButtonHeld = true,
                                           .orbitModifierHeld = true});

    CHECK(ownership.drag == CameraDrag::Fly);
}

TEST_CASE("Input ownership: flying goes on while the fly button is held",
          "[editor][input_ownership]") {
    SECTION("away from the tool UI") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Fly, .flyButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::Fly);
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("whatever the tool UI wants") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Fly,
                                               .flyButtonHeld = true,
                                               .toolUiWantsMouse = true,
                                               .toolUiWantsKeyboard = true});

        CHECK(ownership.drag == CameraDrag::Fly);
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("ignoring the orbit button") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Fly,
                                               .flyButtonHeld = true,
                                               .orbitButtonPressed = true,
                                               .orbitButtonHeld = true,
                                               .orbitModifierHeld = true});

        CHECK(ownership.drag == CameraDrag::Fly);
    }
}

TEST_CASE("Input ownership: orbiting goes on while the orbit button is held",
          "[editor][input_ownership]") {
    SECTION("after the modifier is released") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Orbit, .orbitButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::Orbit);
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("whatever the tool UI wants") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Orbit,
                                               .orbitButtonHeld = true,
                                               .toolUiWantsMouse = true,
                                               .toolUiWantsKeyboard = true});

        CHECK(ownership.drag == CameraDrag::Orbit);
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("ignoring the fly button") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Orbit,
                                               .flyButtonPressed = true,
                                               .flyButtonHeld = true,
                                               .orbitButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::Orbit);
    }
}

TEST_CASE("Input ownership: a drag ends when its own button is no longer held",
          "[editor][input_ownership]") {
    SECTION("flying, released") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Fly});

        CHECK(ownership.drag == CameraDrag::None);
        // The keys of the frame it ends in were pressed while the drag owned the keyboard.
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("flying, released and pressed again between two frames") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Fly, .flyButtonPressed = true});

        CHECK(ownership.drag == CameraDrag::None);
    }
    SECTION("flying, with the orbit button held") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Fly,
                                               .orbitButtonPressed = true,
                                               .orbitButtonHeld = true,
                                               .orbitModifierHeld = true});

        CHECK(ownership.drag == CameraDrag::None);
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("orbiting, released with the modifier still held") {
        const auto ownership =
            arbitrateInput({.drag = CameraDrag::Orbit, .orbitModifierHeld = true});

        CHECK(ownership.drag == CameraDrag::None);
        CHECK_FALSE(ownership.shortcuts);
    }
    SECTION("orbiting, with the fly button held") {
        const auto ownership = arbitrateInput(
            {.drag = CameraDrag::Orbit, .flyButtonPressed = true, .flyButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::None);
    }
}

TEST_CASE("Input ownership: shortcuts apply only while the tool UI does not want the keyboard",
          "[editor][input_ownership]") {
    CHECK(arbitrateInput({}).shortcuts);
    CHECK(arbitrateInput({.toolUiWantsMouse = true}).shortcuts);
    CHECK(arbitrateInput({.orbitModifierHeld = true}).shortcuts);
    CHECK_FALSE(arbitrateInput({.toolUiWantsKeyboard = true}).shortcuts);
}

TEST_CASE("Input ownership: nothing starts a drag while the drag buttons are up",
          "[editor][input_ownership]") {
    for (const bool modifier : {false, true}) {
        for (const bool wantsMouse : {false, true}) {
            for (const bool wantsKeyboard : {false, true}) {
                const InputOwnershipFacts facts{.orbitModifierHeld = modifier,
                                                .toolUiWantsMouse = wantsMouse,
                                                .toolUiWantsKeyboard = wantsKeyboard};
                CHECK(arbitrateInput(facts).drag == CameraDrag::None);
            }
        }
    }
}

TEST_CASE("Input ownership: panning starts on a press of the pan button over the scene",
          "[editor][input_ownership]") {
    SECTION("without the orbit modifier") {
        const auto ownership = arbitrateInput({.panButtonPressed = true, .panButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::Pan);
        CHECK_FALSE(ownership.shortcuts);
        CHECK_FALSE(ownership.wheelDollies);
    }
    SECTION("with the orbit modifier") {
        const auto ownership = arbitrateInput(
            {.orbitModifierHeld = true, .panButtonPressed = true, .panButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::Pan);
    }
    SECTION("but not over a panel") {
        const auto ownership = arbitrateInput(
            {.panButtonPressed = true, .panButtonHeld = true, .toolUiWantsMouse = true});

        CHECK(ownership.drag == CameraDrag::None);
        CHECK(ownership.shortcuts);
    }
    SECTION("nor by holding it without a press") {
        CHECK(arbitrateInput({.panButtonHeld = true}).drag == CameraDrag::None);
    }
    SECTION("nor by a tap between two frames") {
        CHECK(arbitrateInput({.panButtonPressed = true}).drag == CameraDrag::None);
    }
}

TEST_CASE("Input ownership: flying wins over orbiting, and orbiting over panning",
          "[editor][input_ownership]") {
    SECTION("all three pressed in one frame") {
        const auto ownership = arbitrateInput({.flyButtonPressed = true,
                                               .flyButtonHeld = true,
                                               .orbitButtonPressed = true,
                                               .orbitButtonHeld = true,
                                               .orbitModifierHeld = true,
                                               .panButtonPressed = true,
                                               .panButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::Fly);
    }
    SECTION("flying and panning") {
        const auto ownership = arbitrateInput({.flyButtonPressed = true,
                                               .flyButtonHeld = true,
                                               .panButtonPressed = true,
                                               .panButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::Fly);
    }
    SECTION("orbiting and panning") {
        const auto ownership = arbitrateInput({.orbitButtonPressed = true,
                                               .orbitButtonHeld = true,
                                               .orbitModifierHeld = true,
                                               .panButtonPressed = true,
                                               .panButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::Orbit);
    }
}

TEST_CASE("Input ownership: panning goes on while the pan button is held",
          "[editor][input_ownership]") {
    SECTION("whatever the tool UI wants") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Pan,
                                               .panButtonHeld = true,
                                               .toolUiWantsMouse = true,
                                               .toolUiWantsKeyboard = true});

        CHECK(ownership.drag == CameraDrag::Pan);
        CHECK_FALSE(ownership.shortcuts);
        CHECK_FALSE(ownership.wheelDollies);
    }
    SECTION("ignoring the other drag buttons") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Pan,
                                               .flyButtonPressed = true,
                                               .flyButtonHeld = true,
                                               .orbitButtonPressed = true,
                                               .orbitButtonHeld = true,
                                               .orbitModifierHeld = true,
                                               .panButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::Pan);
    }
    SECTION("and the other drags ignore it") {
        CHECK(arbitrateInput({.drag = CameraDrag::Fly,
                              .flyButtonHeld = true,
                              .panButtonPressed = true,
                              .panButtonHeld = true})
                  .drag == CameraDrag::Fly);
        CHECK(arbitrateInput({.drag = CameraDrag::Orbit,
                              .orbitButtonHeld = true,
                              .panButtonPressed = true,
                              .panButtonHeld = true})
                  .drag == CameraDrag::Orbit);
    }
}

TEST_CASE("Input ownership: panning ends when the pan button is no longer held",
          "[editor][input_ownership]") {
    SECTION("released") {
        const auto ownership = arbitrateInput({.drag = CameraDrag::Pan});

        CHECK(ownership.drag == CameraDrag::None);
        CHECK_FALSE(ownership.shortcuts);
        CHECK_FALSE(ownership.wheelDollies);
    }
    SECTION("released with the fly button held") {
        const auto ownership = arbitrateInput(
            {.drag = CameraDrag::Pan, .flyButtonPressed = true, .flyButtonHeld = true});

        CHECK(ownership.drag == CameraDrag::None);
    }
}

TEST_CASE("Input ownership: the wheel dollies only over the scene while no drag runs",
          "[editor][input_ownership]") {
    SECTION("over the scene") {
        CHECK(arbitrateInput({}).wheelDollies);
        CHECK(arbitrateInput({.orbitModifierHeld = true}).wheelDollies);
        CHECK(arbitrateInput({.toolUiWantsKeyboard = true}).wheelDollies);
    }
    SECTION("not over a panel, which scrolls") {
        CHECK_FALSE(arbitrateInput({.toolUiWantsMouse = true}).wheelDollies);
    }
    SECTION("not while flying, which changes the speed instead") {
        CHECK_FALSE(arbitrateInput({.flyButtonPressed = true, .flyButtonHeld = true}).wheelDollies);
        CHECK_FALSE(arbitrateInput({.drag = CameraDrag::Fly, .flyButtonHeld = true}).wheelDollies);
    }
    SECTION("not while orbiting or panning") {
        CHECK_FALSE(
            arbitrateInput(
                {.orbitButtonPressed = true, .orbitButtonHeld = true, .orbitModifierHeld = true})
                .wheelDollies);
        CHECK_FALSE(
            arbitrateInput({.drag = CameraDrag::Orbit, .orbitButtonHeld = true}).wheelDollies);
        CHECK_FALSE(arbitrateInput({.panButtonPressed = true, .panButtonHeld = true}).wheelDollies);
    }
    SECTION("not in the frame a drag ends, whose wheel turned while the drag ran") {
        CHECK_FALSE(arbitrateInput({.drag = CameraDrag::Fly}).wheelDollies);
        CHECK_FALSE(arbitrateInput({.drag = CameraDrag::Orbit}).wheelDollies);
    }
}

TEST_CASE("Input ownership: a click picks only over the scene while no drag runs",
          "[editor][input_ownership]") {
    // The pick button is the orbit button, so a press of it is both.
    SECTION("over the scene") {
        const auto ownership = arbitrateInput(
            {.orbitButtonPressed = true, .orbitButtonHeld = true, .pickButtonPressed = true});

        CHECK(ownership.picks);
        CHECK(ownership.drag == CameraDrag::None);
    }
    SECTION("not without a press") {
        CHECK_FALSE(arbitrateInput({}).picks);
        CHECK_FALSE(arbitrateInput({.orbitButtonHeld = true}).picks);
    }
    SECTION("not over a panel, which gets the click") {
        CHECK_FALSE(arbitrateInput({.orbitButtonPressed = true,
                                    .orbitButtonHeld = true,
                                    .pickButtonPressed = true,
                                    .toolUiWantsMouse = true})
                        .picks);
    }
    SECTION("not when the press starts an orbit") {
        const auto ownership = arbitrateInput({.orbitButtonPressed = true,
                                               .orbitButtonHeld = true,
                                               .orbitModifierHeld = true,
                                               .pickButtonPressed = true});

        CHECK(ownership.drag == CameraDrag::Orbit);
        CHECK_FALSE(ownership.picks);
    }
    SECTION("not while another drag runs, or in the frame it ends") {
        CHECK_FALSE(arbitrateInput({.drag = CameraDrag::Fly,
                                    .flyButtonHeld = true,
                                    .orbitButtonPressed = true,
                                    .orbitButtonHeld = true,
                                    .pickButtonPressed = true})
                        .picks);
        CHECK_FALSE(arbitrateInput({.drag = CameraDrag::Pan,
                                    .orbitButtonPressed = true,
                                    .orbitButtonHeld = true,
                                    .pickButtonPressed = true})
                        .picks);
    }
}

TEST_CASE("Input ownership: a press of the pick button on the gizmo goes to the gizmo",
          "[editor][input_ownership]") {
    SECTION("rather than picking") {
        const auto ownership = arbitrateInput({.orbitButtonPressed = true,
                                               .orbitButtonHeld = true,
                                               .pickButtonPressed = true,
                                               .gizmoHovered = true});

        CHECK(ownership.gizmo);
        CHECK_FALSE(ownership.picks);
        CHECK(ownership.drag == CameraDrag::None);
    }
    SECTION("but with the orbit modifier it orbits, and the gizmo gets nothing") {
        const auto ownership = arbitrateInput({.orbitButtonPressed = true,
                                               .orbitButtonHeld = true,
                                               .orbitModifierHeld = true,
                                               .pickButtonPressed = true,
                                               .gizmoHovered = true});

        CHECK(ownership.drag == CameraDrag::Orbit);
        CHECK_FALSE(ownership.gizmo);
        CHECK_FALSE(ownership.picks);
    }
    SECTION("and the fly and pan buttons still start their drags over it") {
        CHECK(
            arbitrateInput({.flyButtonPressed = true, .flyButtonHeld = true, .gizmoHovered = true})
                .drag == CameraDrag::Fly);
        CHECK(
            arbitrateInput({.panButtonPressed = true, .panButtonHeld = true, .gizmoHovered = true})
                .drag == CameraDrag::Pan);
    }
}

TEST_CASE("Input ownership: the gizmo may be used only while no camera drag runs",
          "[editor][input_ownership]") {
    SECTION("over the scene") {
        CHECK(arbitrateInput({}).gizmo);
        CHECK(arbitrateInput({.gizmoHovered = true}).gizmo);
    }
    SECTION("not while a camera drag runs") {
        CHECK_FALSE(arbitrateInput({.drag = CameraDrag::Fly, .flyButtonHeld = true}).gizmo);
        CHECK_FALSE(arbitrateInput({.drag = CameraDrag::Orbit, .orbitButtonHeld = true}).gizmo);
        CHECK_FALSE(arbitrateInput({.drag = CameraDrag::Pan, .panButtonHeld = true}).gizmo);
    }
    SECTION("nor in the frame one starts or ends") {
        CHECK_FALSE(arbitrateInput({.flyButtonPressed = true, .flyButtonHeld = true}).gizmo);
        CHECK_FALSE(arbitrateInput({.drag = CameraDrag::Pan}).gizmo);
    }
    SECTION("nor while the tool UI has the mouse, such as for a drag begun on a panel") {
        CHECK_FALSE(arbitrateInput({.toolUiWantsMouse = true}).gizmo);
    }
    SECTION("but while it is hovered, whatever the tool UI wants") {
        // ImGuizmo tells the tool UI it wants the mouse in the frame after the cursor reaches a
        // handle; were that to turn the gizmo off, it would be usable only every other frame.
        CHECK(arbitrateInput({.toolUiWantsMouse = true, .gizmoHovered = true}).gizmo);
        CHECK(arbitrateInput({.orbitButtonPressed = true,
                              .orbitButtonHeld = true,
                              .pickButtonPressed = true,
                              .toolUiWantsMouse = true,
                              .gizmoHovered = true})
                  .gizmo);
    }
}

TEST_CASE("Input ownership: a gizmo drag owns the mouse until it ends",
          "[editor][input_ownership]") {
    // ImGuizmo tells the tool UI it wants the mouse while it is dragged.
    const InputOwnershipFacts dragging{
        .orbitButtonHeld = true, .toolUiWantsMouse = true, .gizmoDragging = true};

    SECTION("it goes on") {
        CHECK(arbitrateInput(dragging).gizmo);
    }
    SECTION("no camera drag starts") {
        auto facts = dragging;
        facts.flyButtonPressed = true;
        facts.flyButtonHeld = true;
        facts.panButtonPressed = true;
        facts.panButtonHeld = true;
        facts.orbitModifierHeld = true;

        const auto ownership = arbitrateInput(facts);
        CHECK(ownership.drag == CameraDrag::None);
        CHECK(ownership.gizmo);
    }
    SECTION("no shortcut applies, the wheel does not dolly, and nothing is picked") {
        auto facts = dragging;
        facts.pickButtonPressed = true;

        const auto ownership = arbitrateInput(facts);
        CHECK_FALSE(ownership.shortcuts);
        CHECK_FALSE(ownership.wheelDollies);
        CHECK_FALSE(ownership.picks);
    }
    SECTION("whatever the tool UI wants") {
        auto facts = dragging;
        facts.toolUiWantsMouse = false;

        const auto ownership = arbitrateInput(facts);
        CHECK(ownership.gizmo);
        CHECK_FALSE(ownership.shortcuts);
        CHECK_FALSE(ownership.wheelDollies);
    }
}
