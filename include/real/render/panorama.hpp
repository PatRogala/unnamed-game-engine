#ifndef REAL_RENDER_PANORAMA_HPP
#define REAL_RENDER_PANORAMA_HPP

#include <glm/ext/vector_int2.hpp>
#include <glm/vec3.hpp>

#include <span>

// What the renderer works out on the CPU from an equirectangular panorama before it makes an
// environment of it (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md): it clamps the
// sun away, then measures how brightly the rest lights a surface facing straight up, to scale it to
// the illuminance the application asks for. Pure functions, so that tests can check them without a
// GPU.
//
// A panorama's pixels are as asset::HdrImage holds them: linear RGB, three floats per pixel, none
// negative, row by row from the top, with no padding between rows. Which direction each pixel sees
// is set out in docs/math-conventions.md: the top row looks up, along +Y, and the bottom row down;
// the middle column looks along −Z, and the columns to its right turn towards +X.

namespace real::render {

// How bright a linear RGB colour looks: its luminance, the Y of CIE XYZ, with the weights of the
// sRGB primaries the engine's linear colours use (ITU-R BT.709).
[[nodiscard]] float luminance(glm::vec3 color) noexcept;

// Scales every pixel whose luminance is above the ceiling down to the ceiling's luminance, keeping
// the ratio of its channels and so its hue; leaves the others as they are. The pixels' count must
// be a multiple of three, and the ceiling positive.
void clampLuminance(std::span<float> pixels, float ceiling);

// The illuminance, in lux, a surface facing straight up receives from the panorama when its pixels
// are luminances in nits: the integral of luminance × max(0, cos θ), with θ the angle from +Y, over
// every direction. Each pixel stands for the patch of the sphere between its edges' angles, and its
// luminance is weighted by that patch's integral of max(0, cos θ), which is exact for a panorama
// whose rows are each of one colour, such as one of one colour throughout, which gives π times its
// luminance. The size must be positive in both directions, and hold as many pixels as there are.
[[nodiscard]] float upwardIlluminance(glm::ivec2 size, std::span<const float> pixels);

} // namespace real::render

#endif // REAL_RENDER_PANORAMA_HPP
