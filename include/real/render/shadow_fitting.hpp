#ifndef REAL_RENDER_SHADOW_FITTING_HPP
#define REAL_RENDER_SHADOW_FITTING_HPP

#include "real/render/camera.hpp"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

// Where the directional light's shadow map lies in the world: what the renderer computes every
// frame before it draws the shadow map (docs/adr/0028-directional-light-shadows.md). Pure
// functions, so that tests can check them without a GPU.

namespace real::render {

// A ball in world space.
struct BoundingSphere {
    // In metres.
    glm::vec3 center{0.0F, 0.0F, 0.0F};
    // In metres, not negative.
    float radius = 0.0F;
};

// The smallest sphere around the part of the camera's view between its near plane and
// shadowDistance metres in front of it, for a view aspectRatio times as wide as it is tall. Its
// centre lies on the camera's line of sight, and its radius depends only on the field of view, the
// aspect ratio, the near plane and the shadow distance, not on where the camera is or which way it
// looks. The shadow distance must be finite and beyond the near plane.
[[nodiscard]] BoundingSphere viewBoundingSphere(const Camera& camera, float aspectRatio,
                                                float shadowDistance);

// The width, in metres, of one texel of a square shadow map of shadowMapSize texels along each side
// fitted around viewBoundingSphere(), as shadowClipFromWorld() fits it: the sphere's diameter
// divided by the number of texels. The shadow distance must be finite and beyond the near plane,
// and shadowMapSize positive.
[[nodiscard]] float shadowTexelSize(const Camera& camera, float aspectRatio, float shadowDistance,
                                    int shadowMapSize);

// Maps world space to the shadow map's clip space (see "shadow map" in CONTEXT.md): an orthographic
// projection along lightDirection, the way the light travels, around viewBoundingSphere(), for a
// square shadow map of shadowMapSize texels along each side.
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
// lightDirection may have any length but zero, and may point straight up or down. shadowMapSize
// must be positive.
[[nodiscard]] glm::mat4 shadowClipFromWorld(const Camera& camera, float aspectRatio,
                                            glm::vec3 lightDirection, float shadowDistance,
                                            int shadowMapSize);

} // namespace real::render

#endif // REAL_RENDER_SHADOW_FITTING_HPP
