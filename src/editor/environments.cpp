#include "real/editor/environments.hpp"

#include "real/asset/error.hpp"
#include "real/io/utf8_path.hpp"
#include "real/log.hpp"
#include "real/platform/error.hpp"
#include "real/platform/platform.hpp"
#include "real/render/error.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <ranges>
#include <utility>

namespace real::editor {

namespace {

// Makes an environment of the panorama as bright as asked, logging why it could not be made.
std::optional<render::Environment> makeEnvironment(render::Renderer& renderer,
                                                   const asset::HdrImage& panorama,
                                                   EnvironmentBrightness brightness,
                                                   std::string_view name) {
    auto environment =
        renderer.createEnvironment({.size = panorama.size,
                                    .pixels = panorama.pixels,
                                    .illuminance = brightness.illuminance,
                                    .luminanceCeiling = brightness.luminanceCeiling});
    if (!environment) {
        REAL_LOG_ERROR(Editor, "could not make an environment of '{}': {}", name,
                       render::toString(environment.error()));
        return std::nullopt;
    }
    return std::move(*environment);
}

// The index into kEnvironmentChoices of the scene's panorama, if it names one the editor offers.
std::optional<std::size_t> offeredChoice(const scene::Environment& environment) {
    return environment.panorama ? environmentChoice(*environment.panorama) : std::nullopt;
}

} // namespace

std::optional<std::size_t> environmentChoice(std::string_view panorama) {
    const auto found = std::ranges::find(kEnvironmentChoices, panorama, &EnvironmentChoice::file);
    if (found == kEnvironmentChoices.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(found - kEnvironmentChoices.begin());
}

std::optional<std::string> dropUnofferedPanorama(scene::Environment& environment) {
    if (!environment.panorama || environmentChoice(*environment.panorama)) {
        return std::nullopt;
    }
    std::string message =
        std::format("The environment '{}' is not one the editor offers, so the scene has none.",
                    *environment.panorama);
    environment.panorama.reset();
    return message;
}

EnvironmentBrightness brightnessOf(const scene::Environment& environment) {
    return {.illuminance = environment.illuminance,
            .luminanceCeiling = environment.luminanceCeiling};
}

Environments createEnvironments(render::Renderer& renderer) {
    Environments environments;
    const auto directory = platform::executableDirectory();
    if (!directory) {
        REAL_LOG_ERROR(Editor, "could not find the panoramas: {}",
                       platform::toString(directory.error()));
        return environments;
    }
    for (auto&& [made, choice] : std::views::zip(environments, kEnvironmentChoices)) {
        const std::filesystem::path path = *directory / "assets" / choice.file;
        auto panorama = asset::loadHdrImage(path);
        if (!panorama) {
            REAL_LOG_ERROR(Editor, "could not load the panorama '{}': {}", io::toUtf8(path),
                           asset::toString(panorama.error()));
            continue;
        }
        const EnvironmentBrightness brightness;
        auto environment = makeEnvironment(renderer, *panorama, brightness, io::toUtf8(path));
        if (!environment) {
            continue;
        }
        made.emplace(LoadedEnvironment{.panorama = std::move(*panorama),
                                       .environment = std::move(*environment),
                                       .brightness = brightness});
    }
    return environments;
}

scene::Environment defaultEnvironment(const Environments& environments) {
    const auto made = std::ranges::find_if(
        environments, [](const auto& environment) { return environment.has_value(); });
    scene::Environment environment;
    if (made != environments.end()) {
        const auto index = static_cast<std::size_t>(made - environments.begin());
        environment.panorama = std::string{kEnvironmentChoices.at(index).file};
    }
    return environment;
}

const render::Environment* chosenEnvironment(const Environments& environments,
                                             const scene::Environment& environment) {
    const std::optional<std::size_t> choice = offeredChoice(environment);
    if (!choice) {
        return nullptr;
    }
    const std::optional<LoadedEnvironment>& loaded = environments.at(*choice);
    return loaded ? &loaded->environment : nullptr;
}

void matchBrightness(render::Renderer& renderer, Environments& environments,
                     scene::Environment& environment, EnvironmentBrightness& editedBrightness) {
    const std::optional<std::size_t> choice = offeredChoice(environment);
    if (!choice) {
        return;
    }
    std::optional<LoadedEnvironment>& chosen = environments.at(*choice);
    const EnvironmentBrightness wanted = brightnessOf(environment);
    if (!chosen || chosen->brightness == wanted) {
        return;
    }
    LoadedEnvironment& loaded = *chosen;
    const char* const name = kEnvironmentChoices.at(*choice).name;
    auto remade = makeEnvironment(renderer, loaded.panorama, wanted, name);
    if (!remade) {
        environment.illuminance = loaded.brightness.illuminance;
        environment.luminanceCeiling = loaded.brightness.luminanceCeiling;
        editedBrightness = loaded.brightness;
        return;
    }
    loaded.environment = std::move(*remade);
    loaded.brightness = wanted;
    REAL_LOG_INFO(Editor, "environment {} made again at {:.0f} lux, clamped at {}", name,
                  wanted.illuminance, wanted.luminanceCeiling);
}

} // namespace real::editor
