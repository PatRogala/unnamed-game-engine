#include "real/editor/input_ownership.hpp"

namespace real::editor {

namespace {

CameraDrag continuedDrag(const InputOwnershipFacts& facts) noexcept {
    switch (facts.drag) {
    case CameraDrag::Fly:
        return facts.flyButtonHeld ? CameraDrag::Fly : CameraDrag::None;
    case CameraDrag::Orbit:
        return facts.orbitButtonHeld ? CameraDrag::Orbit : CameraDrag::None;
    case CameraDrag::Pan:
        return facts.panButtonHeld ? CameraDrag::Pan : CameraDrag::None;
    case CameraDrag::None:
        break;
    }
    return CameraDrag::None;
}

CameraDrag startedDrag(const InputOwnershipFacts& facts) noexcept {
    if (facts.drag != CameraDrag::None || facts.toolUiWantsMouse || facts.gizmoDragging) {
        return CameraDrag::None;
    }
    if (facts.flyButtonPressed && facts.flyButtonHeld) {
        return CameraDrag::Fly;
    }
    if (facts.orbitButtonPressed && facts.orbitButtonHeld && facts.orbitModifierHeld) {
        return CameraDrag::Orbit;
    }
    if (facts.panButtonPressed && facts.panButtonHeld) {
        return CameraDrag::Pan;
    }
    return CameraDrag::None;
}

} // namespace

InputOwnership arbitrateInput(const InputOwnershipFacts& facts) noexcept {
    const CameraDrag drag =
        facts.drag != CameraDrag::None ? continuedDrag(facts) : startedDrag(facts);
    const bool noCameraDrag = facts.drag == CameraDrag::None && drag == CameraDrag::None;
    const bool noDrag = noCameraDrag && !facts.gizmoDragging;
    return {.drag = drag,
            .shortcuts = noDrag && !facts.toolUiWantsKeyboard,
            .wheelDollies = noDrag && !facts.toolUiWantsMouse,
            .picks =
                noDrag && !facts.toolUiWantsMouse && facts.pickButtonPressed && !facts.gizmoHovered,
            // ImGuizmo itself makes the tool UI want the mouse in the frame after the cursor
            // reaches a handle, so a hovered gizmo stays usable whatever the tool UI wants.
            .gizmo = noCameraDrag &&
                     (facts.gizmoDragging || facts.gizmoHovered || !facts.toolUiWantsMouse)};
}

} // namespace real::editor
