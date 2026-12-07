#ifndef REAL_TESTS_SHADING_REFERENCE_HPP
#define REAL_TESTS_SHADING_REFERENCE_HPP

#include "real/render/renderer.hpp"

#include <glm/common.hpp>
#include <glm/exponential.hpp>
#include <glm/geometric.hpp>
#include <glm/packing.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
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

inline float schlickWeight(float vDotH) {
    return std::pow(1.0F - vDotH, 5.0F);
}

inline glm::vec3 schlickFresnel(glm::vec3 f0, float vDotH) {
    return f0 + ((1.0F - f0) * schlickWeight(vDotH));
}

// The BRDF lookup table, as src/render/shaders/brdf_lookup_table.hlsl computes it.

inline constexpr std::uint32_t kBrdfSampleCount = 1024;

inline std::uint32_t reverseBits(std::uint32_t bits) {
    bits = ((bits >> 1U) & 0x55555555U) | ((bits & 0x55555555U) << 1U);
    bits = ((bits >> 2U) & 0x33333333U) | ((bits & 0x33333333U) << 2U);
    bits = ((bits >> 4U) & 0x0F0F0F0FU) | ((bits & 0x0F0F0F0FU) << 4U);
    bits = ((bits >> 8U) & 0x00FF00FFU) | ((bits & 0x00FF00FFU) << 8U);
    return (bits >> 16U) | (bits << 16U);
}

inline glm::vec2 hammersley(std::uint32_t i, std::uint32_t count) {
    return {static_cast<float>(i) / static_cast<float>(count),
            static_cast<float>(reverseBits(i)) * 2.3283064365386963e-10F};
}

inline glm::vec3 importanceSampleGgx(glm::vec2 xi, float alpha) {
    const float phi = 2.0F * kPi * xi.x;
    const float alphaSquared = alpha * alpha;
    const float cosTheta = std::sqrt((1.0F - xi.y) / (1.0F + ((alphaSquared - 1.0F) * xi.y)));
    const float sinTheta = std::sqrt(glm::max(1.0F - (cosTheta * cosTheta), 0.0F));
    return {sinTheta * std::cos(phi), sinTheta * std::sin(phi), cosTheta};
}

// The scale and the bias the specular BRDF applies to F0 at N·V and roughness, estimated from
// kBrdfSampleCount importance-sampled half vectors.
inline glm::vec2 integrateBrdf(float nDotV, float roughness) {
    const float alpha = roughness * roughness;
    const glm::vec3 towardsView{std::sqrt(1.0F - (nDotV * nDotV)), 0.0F, nDotV};
    glm::vec2 scaleBias{0.0F};
    for (std::uint32_t i = 0; i < kBrdfSampleCount; ++i) {
        const glm::vec3 halfVector = importanceSampleGgx(hammersley(i, kBrdfSampleCount), alpha);
        const glm::vec3 towardsLight =
            (2.0F * glm::dot(towardsView, halfVector) * halfVector) - towardsView;
        const float nDotL = glm::clamp(towardsLight.z, 0.0F, 1.0F);
        if (nDotL > 0.0F) {
            const float nDotH = glm::clamp(halfVector.z, 0.0F, 1.0F);
            const float vDotH = glm::clamp(glm::dot(towardsView, halfVector), 0.0F, 1.0F);
            const float weight =
                smithVisibility(nDotL, nDotV, alpha) * 4.0F * vDotH * nDotL / nDotH;
            const float fresnel = schlickWeight(vDotH);
            scaleBias += glm::vec2{(1.0F - fresnel) * weight, fresnel * weight};
        }
    }
    return scaleBias / static_cast<float>(kBrdfSampleCount);
}

// The table's texel at column x and row y, rounded to 16-bit floats as the GPU stores it.
inline glm::vec2 brdfLookupTableTexel(int x, int y) {
    const auto size = static_cast<float>(render::detail::kBrdfLookupTableSize);
    const glm::vec2 integrated =
        integrateBrdf((static_cast<float>(x) + 0.5F) / size, (static_cast<float>(y) + 0.5F) / size);
    return glm::unpackHalf2x16(glm::packHalf2x16(integrated));
}

// The table sampled at (N·V, roughness) as the mesh pipeline's clamped sampler does: bilinearly
// between the four nearest texels' centres, the edge texels' values beyond them.
inline glm::vec2 brdfLookupTable(float nDotV, float roughness) {
    constexpr int kSize = render::detail::kBrdfLookupTableSize;
    const glm::vec2 position =
        (glm::vec2{nDotV, roughness} * static_cast<float>(kSize)) - glm::vec2{0.5F};
    const glm::vec2 first = glm::floor(position);
    const glm::vec2 fraction = position - first;
    const auto column = [](float index) {
        return std::clamp(static_cast<int>(index), 0, kSize - 1);
    };
    const int x0 = column(first.x);
    const int x1 = column(first.x + 1.0F);
    const int y0 = column(first.y);
    const int y1 = column(first.y + 1.0F);
    const glm::vec2 bottom =
        glm::mix(brdfLookupTableTexel(x0, y0), brdfLookupTableTexel(x1, y0), fraction.x);
    const glm::vec2 top =
        glm::mix(brdfLookupTableTexel(x0, y1), brdfLookupTableTexel(x1, y1), fraction.x);
    return glm::mix(bottom, top, fraction.y);
}

// The fraction of a uniform environment's light a surface reflects as specular, from the BRDF
// lookup table.
inline glm::vec3 environmentBrdf(glm::vec3 f0, float roughness, float nDotV) {
    const glm::vec2 scaleBias = brdfLookupTable(nDotV, roughness);
    return (f0 * scaleBias.x) + scaleBias.y;
}

// The scale and the bias of Brian Karis's analytic fit of the same integral, which the renderer
// used before it had the table: "Physically Based Shading on Mobile", Unreal Engine blog, 2014.
inline glm::vec2 karisEnvironmentBrdf(float roughness, float nDotV) {
    const glm::vec4 c0{-1.0F, -0.0275F, -0.572F, 0.022F};
    const glm::vec4 c1{1.0F, 0.0425F, 1.04F, -0.04F};
    const glm::vec4 r = (roughness * c0) + c1;
    const float a004 = (glm::min(r.x * r.x, glm::exp2(-9.28F * nDotV)) * r.x) + r.y;
    return (glm::vec2{-1.04F, 1.04F} * a004) + glm::vec2{r.z, r.w};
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
