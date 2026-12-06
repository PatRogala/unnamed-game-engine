#include "real/editor/input_ownership.hpp"

namespace real::editor {

namespace {

CameraDrag continuedDrag(const InputOwnershipFacts& facts) noexcept {
    switch (facts.drag) {
    case CameraDrag::Fly:
        return facts.flyButtonHeld ? CameraDrag::Fly : CameraDrag::None;
    case CameraDrag::Orbit:
        return facts.orbitButtonHeld ? CameraDrag::Orbit : CameraDrag::None;
    case CameraDrag::None:
        break;
    }
    return CameraDrag::None;
}

CameraDrag startedDrag(const InputOwnershipFacts& facts) noexcept {
    if (facts.drag != CameraDrag::None || facts.toolUiWantsMouse) {
        return CameraDrag::None;
    }
    if (facts.flyButtonPressed && facts.flyButtonHeld) {
        return CameraDrag::Fly;
    }
    if (facts.orbitButtonPressed && facts.orbitButtonHeld && facts.orbitModifierHeld) {
        return CameraDrag::Orbit;
    }
    return CameraDrag::None;
}

} // namespace

InputOwnership arbitrateInput(const InputOwnershipFacts& facts) noexcept {
    const CameraDrag drag =
        facts.drag != CameraDrag::None ? continuedDrag(facts) : startedDrag(facts);
    return {.drag = drag,
            .shortcuts = facts.drag == CameraDrag::None && drag == CameraDrag::None &&
                         !facts.toolUiWantsKeyboard};
}

} // namespace real::editor
