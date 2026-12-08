#include "real/editor/environments.hpp"

#include "real/asset/error.hpp"
#include "real/io/utf8_path.hpp"
#include "real/log.hpp"
#include "real/platform/error.hpp"
#include "real/platform/platform.hpp"
#include "real/render/error.hpp"

#include <algorithm>
#include <filesystem>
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

} // namespace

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

EnvironmentSettings defaultEnvironmentSettings(const Environments& environments) {
    const auto made = std::ranges::find_if(
        environments, [](const auto& environment) { return environment.has_value(); });
    EnvironmentSettings settings;
    if (made != environments.end()) {
        settings.choice = static_cast<std::size_t>(made - environments.begin());
    }
    return settings;
}

const render::Environment* chosenEnvironment(const Environments& environments,
                                             const EnvironmentSettings& settings) {
    if (!settings.choice) {
        return nullptr;
    }
    const std::optional<LoadedEnvironment>& loaded = environments.at(*settings.choice);
    return loaded ? &loaded->environment : nullptr;
}

void matchBrightness(render::Renderer& renderer, Environments& environments,
                     EnvironmentSettings& settings) {
    if (!settings.choice) {
        return;
    }
    std::optional<LoadedEnvironment>& chosen = environments.at(*settings.choice);
    if (!chosen || chosen->brightness == settings.brightness) {
        return;
    }
    LoadedEnvironment& loaded = *chosen;
    const char* const name = kEnvironmentChoices.at(*settings.choice).name;
    auto remade = makeEnvironment(renderer, loaded.panorama, settings.brightness, name);
    if (!remade) {
        settings.brightness = loaded.brightness;
        settings.editedBrightness = loaded.brightness;
        return;
    }
    loaded.environment = std::move(*remade);
    loaded.brightness = settings.brightness;
    REAL_LOG_INFO(Editor, "environment {} made again at {:.0f} lux, clamped at {}", name,
                  settings.brightness.illuminance, settings.brightness.luminanceCeiling);
}

} // namespace real::editor
