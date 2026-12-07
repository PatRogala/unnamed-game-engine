#ifndef REAL_TESTS_SHADING_REFERENCE_HPP
#define REAL_TESTS_SHADING_REFERENCE_HPP

#include "real/render/renderer.hpp"

#include <glm/common.hpp>
#include <glm/exponential.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cmath>
#include <numbers>

// What src/render/shaders/mesh.hlsl computes, written again on the CPU, step for step, so that the
// unit tests can check the BRDF's properties here and the GPU tests can check the shader against
// it. Each function has the shader's function of the same name as its counterpart.
namespace real::tests::shading {

inline constexpr float kPi = std::numbers::pi_v<float>;
inline constexpr float kMinRoughness = 0.045F;
inline constexpr glm::vec3 kDielectricF0{0.04F, 0.04F, 0.04F};

inline glm::vec3 diffuseBrdf(glm::vec3 diffuseColor) {
    return diffuseColor / kPi;
}

inline float ggxDistribution(float nDotH, float alpha) {
    const float alphaSquared = alpha * alpha;
    const float denominator = (nDotH * nDotH * (alphaSquared - 1.0F)) + 1.0F;
    return alphaSquared / (kPi * denominator * denominator);
}

inline float smithVisibility(float nDotL, float nDotV, float alpha) {
    const float alphaSquared = alpha * alpha;
    const float towardsView =
        nDotL * std::sqrt((nDotV * nDotV * (1.0F - alphaSquared)) + alphaSquared);
    const float towardsLight =
        nDotV * std::sqrt((nDotL * nDotL * (1.0F - alphaSquared)) + alphaSquared);
    return 0.5F / (towardsView + towardsLight);
}

inline glm::vec3 schlickFresnel(glm::vec3 f0, float vDotH) {
    return f0 + ((1.0F - f0) * std::pow(1.0F - vDotH, 5.0F));
}

// Karis, "Physically Based Shading on Mobile", 2014.
inline glm::vec3 environmentBrdf(glm::vec3 f0, float roughness, float nDotV) {
    const glm::vec4 c0{-1.0F, -0.0275F, -0.572F, 0.022F};
    const glm::vec4 c1{1.0F, 0.0425F, 1.04F, -0.04F};
    const glm::vec4 r = (roughness * c0) + c1;
    const float a004 = (glm::min(r.x * r.x, glm::exp2(-9.28F * nDotV)) * r.x) + r.y;
    const glm::vec2 ab = (glm::vec2{-1.04F, 1.04F} * a004) + glm::vec2{r.z, r.w};
    return (f0 * ab.x) + ab.y;
}

inline glm::vec3 hemisphereLuminance(const render::AmbientLight& ambient, glm::vec3 direction) {
    return glm::mix(ambient.ground, ambient.sky, (direction.y * 0.5F) + 0.5F);
}

// What a surface point gives before exposure: the material's inputs after their textures, the way
// the surface faces, and the way towards the camera, both one unit long in world space.
struct Surface {
    glm::vec3 baseColor{1.0F, 1.0F, 1.0F};
    float metallic = 1.0F;
    float roughness = 1.0F;
    glm::vec3 normal{0.0F, 0.0F, 1.0F};
    glm::vec3 towardsView{0.0F, 0.0F, 1.0F};
    // mix(1, the occlusion texture's red, occlusionStrength): the part of the ambient light that
    // reaches the point.
    float occlusion = 1.0F;
    // The emissive luminance after its texture, in nits.
    glm::vec3 emissive{0.0F, 0.0F, 0.0F};
};

// The light leaving the surface towards the camera, in nits, split into the BRDF's parts so that
// tests can check each.
struct Shading {
    glm::vec3 directDiffuse{0.0F};
    glm::vec3 directSpecular{0.0F};
    glm::vec3 ambientDiffuse{0.0F};
    glm::vec3 ambientSpecular{0.0F};
    glm::vec3 emitted{0.0F};

    [[nodiscard]] glm::vec3 total() const {
        return directDiffuse + directSpecular + ambientDiffuse + ambientSpecular + emitted;
    }
};

inline Shading shade(const Surface& surface, const render::DirectionalLight& light,
                     const render::AmbientLight& ambient) {
    const float metallic = glm::clamp(surface.metallic, 0.0F, 1.0F);
    const float roughness = glm::clamp(surface.roughness, kMinRoughness, 1.0F);
    const float alpha = roughness * roughness;
    const glm::vec3 diffuseColor = surface.baseColor * (1.0F - metallic);
    const glm::vec3 f0 = glm::mix(kDielectricF0, surface.baseColor, metallic);

    const glm::vec3 normal = surface.normal;
    const glm::vec3 towardsView = surface.towardsView;
    const float nDotV = glm::max(glm::dot(normal, towardsView), 1e-4F);

    Shading shading;
    const glm::vec3 towardsLight = -glm::normalize(light.direction);
    const float nDotL = glm::dot(normal, towardsLight);
    if (nDotL > 0.0F) {
        const glm::vec3 halfVector = glm::normalize(towardsView + towardsLight);
        const float nDotH = glm::clamp(glm::dot(normal, halfVector), 0.0F, 1.0F);
        const float vDotH = glm::clamp(glm::dot(towardsView, halfVector), 0.0F, 1.0F);
        const glm::vec3 fresnel = schlickFresnel(f0, vDotH);
        const glm::vec3 illuminance = light.color * light.illuminance * nDotL;
        shading.directDiffuse = (1.0F - fresnel) * diffuseBrdf(diffuseColor) * illuminance;
        shading.directSpecular = fresnel * ggxDistribution(nDotH, alpha) *
                                 smithVisibility(nDotL, nDotV, alpha) * illuminance;
    }

    const glm::vec3 reflected = glm::reflect(-towardsView, normal);
    shading.ambientDiffuse =
        diffuseColor * hemisphereLuminance(ambient, normal) * surface.occlusion;
    shading.ambientSpecular = hemisphereLuminance(ambient, reflected) *
                              environmentBrdf(f0, roughness, nDotV) * surface.occlusion;
    shading.emitted = surface.emissive;
    return shading;
}

} // namespace real::tests::shading

#endif // REAL_TESTS_SHADING_REFERENCE_HPP
