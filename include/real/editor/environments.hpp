#ifndef REAL_EDITOR_ENVIRONMENTS_HPP
#define REAL_EDITOR_ENVIRONMENTS_HPP

#include "real/asset/hdr_image.hpp"
#include "real/render/renderer.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace real::editor {

// A panorama the Lighting panel offers as the environment, a file in the assets folder next to the
// executable (assets/README.md).
struct EnvironmentChoice {
    const char* name = "";
    std::string_view file;
};

inline constexpr std::array kEnvironmentChoices{
    EnvironmentChoice{.name = "Sunny", .file = "qwantani_noon_puresky_2k.hdr"},
    EnvironmentChoice{.name = "Studio", .file = "studio_small_09_2k.hdr"},
};

// How bright an environment is made, as render::EnvironmentDesc takes it: the illuminance in lux
// it gives a surface facing up, and the luminance ceiling its panorama's sun is clamped to.
struct EnvironmentBrightness {
    float illuminance = render::EnvironmentDesc{}.illuminance;
    float luminanceCeiling = render::EnvironmentDesc{}.luminanceCeiling;

    bool operator==(const EnvironmentBrightness&) const = default;
};

// An environment, the panorama it was made from and how bright it was made, so that it can be made
// again at another brightness without reading the file again. A 2K panorama keeps 24 MiB of floats.
struct LoadedEnvironment {
    asset::HdrImage panorama;
    render::Environment environment;
    EnvironmentBrightness brightness;
};

// One environment per entry of kEnvironmentChoices, in the same order; empty where the panorama
// could not be loaded or the environment made.
using Environments = std::array<std::optional<LoadedEnvironment>, kEnvironmentChoices.size()>;

// Loads every choice's panorama from the assets folder next to the executable and makes its
// environment at the default brightness, logging why any could not be made. The renderer must
// outlive them.
[[nodiscard]] Environments createEnvironments(render::Renderer& renderer);

// What the Lighting panel edits about the environment, as render::FrameDesc takes it.
struct EnvironmentSettings {
    // An index into kEnvironmentChoices; none shows no environment.
    std::optional<std::size_t> choice;
    // In radians; positive turns the environment counterclockwise seen from above.
    float yaw = 0.0F;
    bool shown = true;
    // How bright the chosen environment is to be made.
    EnvironmentBrightness brightness;
    // What the brightness sliders show. It becomes the brightness once a slider is let go, rather
    // than on every step of a drag, since making an environment takes a while.
    EnvironmentBrightness editedBrightness;
};

// The first environment that could be made, shown as the background at the default brightness and
// yaw; no choice if none could.
[[nodiscard]] EnvironmentSettings defaultEnvironmentSettings(const Environments& environments);

// The environment the settings choose, if it could be made; otherwise null. Borrowed from
// environments.
[[nodiscard]] const render::Environment* chosenEnvironment(const Environments& environments,
                                                           const EnvironmentSettings& settings);

// Makes the chosen environment again if it was made at another brightness than the settings ask
// for. The old one is destroyed right away; the renderer frees its GPU memory once no frame in
// flight still uses it. If the new one cannot be made, it is logged, the old one stays, and the
// settings go back to its brightness.
void matchBrightness(render::Renderer& renderer, Environments& environments,
                     EnvironmentSettings& settings);

} // namespace real::editor

#endif // REAL_EDITOR_ENVIRONMENTS_HPP
