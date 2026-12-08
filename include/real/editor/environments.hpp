#ifndef REAL_EDITOR_ENVIRONMENTS_HPP
#define REAL_EDITOR_ENVIRONMENTS_HPP

#include "real/asset/hdr_image.hpp"
#include "real/render/renderer.hpp"
#include "real/scene/lighting.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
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

// The index into kEnvironmentChoices of the choice whose file is panorama, if any.
[[nodiscard]] std::optional<std::size_t> environmentChoice(std::string_view panorama);

// How bright an environment is made, as render::EnvironmentDesc takes it: the illuminance in lux
// it gives a surface facing up, and the luminance ceiling its panorama's sun is clamped to.
struct EnvironmentBrightness {
    float illuminance = render::EnvironmentDesc{}.illuminance;
    float luminanceCeiling = render::EnvironmentDesc{}.luminanceCeiling;

    bool operator==(const EnvironmentBrightness&) const = default;
};

// How bright the scene asks its environment to be made.
[[nodiscard]] EnvironmentBrightness brightnessOf(const scene::Environment& environment);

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

// The scene's default environment, with the panorama of the first environment that could be made;
// none if none could.
[[nodiscard]] scene::Environment defaultEnvironment(const Environments& environments);

// If environment names a panorama the editor does not offer, as a hand-edited scene file may, makes
// it name none, keeping its yaw and brightness, and returns a message for the user saying so.
// Otherwise changes nothing and returns nothing.
[[nodiscard]] std::optional<std::string> dropUnofferedPanorama(scene::Environment& environment);

// The environment made from the scene's panorama, if the editor offers it and it could be made;
// otherwise null. Borrowed from environments.
[[nodiscard]] const render::Environment* chosenEnvironment(const Environments& environments,
                                                           const scene::Environment& environment);

// Makes the chosen environment again if it was made at another brightness than the scene's asks
// for. The old one is destroyed right away; the renderer frees its GPU memory once no frame in
// flight still uses it. If the new one cannot be made, it is logged, the old one stays, and the
// scene's brightness and editedBrightness, what the Lighting panel's sliders show, go back to its
// brightness.
void matchBrightness(render::Renderer& renderer, Environments& environments,
                     scene::Environment& environment, EnvironmentBrightness& editedBrightness);

} // namespace real::editor

#endif // REAL_EDITOR_ENVIRONMENTS_HPP
