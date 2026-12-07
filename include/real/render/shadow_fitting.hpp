#ifndef REAL_RENDER_SHADOW_FITTING_HPP
#define REAL_RENDER_SHADOW_FITTING_HPP

#include "real/render/camera.hpp"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstddef>

// Where the directional light's cascades lie in the world: what the renderer computes every frame
// before it draws their shadow maps (docs/adr/0028-directional-light-shadows.md). Pure functions,
// so that tests can check them without a GPU.

namespace real::render {

// How many cascades (see CONTEXT.md) the view is split into, each with a shadow map of its own.
inline constexpr std::size_t kCascadeCount = 4;

// The part of the camera's view between two distances in front of it, measured along its line of
// sight, in metres: what one cascade covers.
struct ViewSlice {
    float nearDistance = 0.0F;
    float farDistance = 0.0F;
};

// The cascades' slices of the view, nearest first: the first starts at the camera's near plane,
// each of the others where the one before it ends, and the last ends at the shadow distance. Each
// split between two of them blends the evenly spaced split with the logarithmically spaced one, by
// splitBlend: 0 spaces them evenly, 1 logarithmically, which gives each cascade the same ratio of
// far to near and so keeps near shadows sharper. The shadow distance must be finite and beyond the
// near plane, the near plane positive, and splitBlend from 0 to 1.
[[nodiscard]] std::array<ViewSlice, kCascadeCount>
cascadeSlices(float nearPlane, float shadowDistance, float splitBlend);

// A ball in world space.
struct BoundingSphere {
    // In metres.
    glm::vec3 center{0.0F, 0.0F, 0.0F};
    // In metres, not negative.
    float radius = 0.0F;
};

// The smallest sphere around the slice of the camera's view, for a view aspectRatio times as wide
// as it is tall. Its centre lies on the camera's line of sight, and its radius depends only on the
// field of view, the aspect ratio and the slice, not on where the camera is or which way it looks.
// The slice must be finite, start in front of the camera and end beyond its start.
[[nodiscard]] BoundingSphere viewBoundingSphere(const Camera& camera, float aspectRatio,
                                                ViewSlice slice);

// The width, in metres, of one texel of a square shadow map of shadowMapSize texels along each side
// fitted around the slice's viewBoundingSphere(), as shadowClipFromWorld() fits it: the sphere's
// diameter divided by the number of texels. The slice must be as viewBoundingSphere() needs it,
// and shadowMapSize positive.
[[nodiscard]] float shadowTexelSize(const Camera& camera, float aspectRatio, ViewSlice slice,
                                    int shadowMapSize);

// Maps world space to the clip space of the shadow map (see CONTEXT.md) of a cascade covering the
// slice: an orthographic projection along lightDirection, the way the light travels, around the
// slice's viewBoundingSphere(), for a square shadow map of shadowMapSize texels along each side.
//
// - Its width and height are the sphere's diameter, so they stay the same as the camera turns.
// - Its centre is moved to the nearest whole texel, measured in the light's view of the world, so
//   that as the camera moves, the shadow map moves by whole texels and shadow edges do not crawl.
// - Its depth range reaches from the far side of the sphere to well beyond its near side, towards
//   the light, so that what lies outside the view but between it and the light still casts its
//   shadow into the view.
// - Its depth is reversed, as the camera's is (docs/math-conventions.md): the end nearest the
//   light maps to 1, the far side of the sphere to 0. Being orthographic, its w is always 1.
//
// lightDirection may have any length but zero, and may point straight up or down. The slice must
// be as viewBoundingSphere() needs it, and shadowMapSize positive.
[[nodiscard]] glm::mat4 shadowClipFromWorld(const Camera& camera, float aspectRatio,
                                            glm::vec3 lightDirection, ViewSlice slice,
                                            int shadowMapSize);

} // namespace real::render

#endif // REAL_RENDER_SHADOW_FITTING_HPP
