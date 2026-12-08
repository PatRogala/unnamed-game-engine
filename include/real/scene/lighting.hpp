#ifndef REAL_SCENE_LIGHTING_HPP
#define REAL_SCENE_LIGHTING_HPP

#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>

#include <optional>
#include <string>

namespace real::scene {

// The scene's directional light (see CONTEXT.md), as where it stands in the sky. The default is a
// clear noon sun, 45 degrees up, to the right of and behind a camera with no yaw.
struct DirectionalLight {
    // In radians: elevation from 0 at the horizon to pi/2 straight overhead, azimuth from 0
    // towards -Z, turning clockwise seen from above.
    float elevation = glm::radians(45.0F);
    float azimuth = glm::radians(120.0F);
    // Linear, not sRGB-encoded, each channel from 0 to 1: the light's tint, not its strength.
    glm::vec3 color{1.0F, 1.0F, 1.0F};
    // In lux, as the light gives a surface facing it. Not negative.
    float illuminance = 100'000.0F;

    bool operator==(const DirectionalLight&) const = default;
};

// The scene's ambient light (see CONTEXT.md): what the sky and the ground each give, as a tint and
// a luminance kept apart, as the directional light's colour and illuminance are, so that dimming
// one to nothing does not lose its tint. Colours are linear, not sRGB-encoded, with the brightest
// channel 1; luminances are in nits and not negative. The default is a clear noon's blue sky and
// darker, warmer ground.
struct AmbientLight {
    glm::vec3 skyColor = glm::vec3{4'000.0F, 5'000.0F, 6'500.0F} / 6'500.0F;
    float skyLuminance = 6'500.0F;
    glm::vec3 groundColor = glm::vec3{2'500.0F, 2'200.0F, 1'800.0F} / 2'500.0F;
    float groundLuminance = 2'500.0F;

    bool operator==(const AmbientLight&) const = default;
};

// The scene's environment (see CONTEXT.md). It is kept, yaw and brightness included, while no
// panorama is chosen, so that choosing one again finds them as they were.
struct Environment {
    // The file name of the panorama it is made from, as the editor offers it; none shows no
    // environment.
    std::optional<std::string> panorama;
    // In radians; positive turns the environment counterclockwise seen from above.
    float yaw = 0.0F;
    // Whether it is seen behind the scene; it lights the scene either way.
    bool shown = true;
    // The illuminance in lux it gives a surface facing up, once its sun is clamped away. Positive.
    float illuminance = 16'000.0F;
    // The luminance, in the panorama's own units, its pixels are clamped to, keeping its sun from
    // lighting the scene a second time. Positive.
    float luminanceCeiling = 1.5F;

    bool operator==(const Environment&) const = default;
};

// The lighting a scene is seen in (see "scene" in CONTEXT.md). The default is a clear noon with no
// environment, at the exposure that suits it.
struct Lighting {
    DirectionalLight light;
    AmbientLight ambient;
    Environment environment;
    // The exposure, in EV100, that suits the lighting (see CONTEXT.md).
    float ev100 = 15.0F;

    bool operator==(const Lighting&) const = default;
};

} // namespace real::scene

#endif // REAL_SCENE_LIGHTING_HPP
