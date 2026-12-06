#include "real/editor/input_ownership.hpp"

namespace real::editor {

InputOwnership arbitrateInput(const InputOwnershipFacts& facts) noexcept {
    const bool starts =
        !facts.flying && facts.flyButtonPressed && facts.flyButtonHeld && !facts.toolUiWantsMouse;
    const bool flying = facts.flyButtonHeld && (facts.flying || starts);
    return {.flying = flying, .shortcuts = !facts.flying && !flying && !facts.toolUiWantsKeyboard};
}

} // namespace real::editor
