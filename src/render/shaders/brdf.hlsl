#ifndef REAL_RENDER_SHADERS_BRDF_HLSL
#define REAL_RENDER_SHADERS_BRDF_HLSL

// The specular part of glTF 2.0's metallic-roughness BRDF, as its Appendix B describes it:
// https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#appendix-b-brdf-implementation
// The mesh pipeline shades with it, and the BRDF lookup table integrates it, so that the two agree
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md). tests/shading_reference.hpp
// computes the same on the CPU for the tests to check against.

static const float kPi = 3.14159265358979;

// The Trowbridge-Reitz (GGX) distribution of microfacet normals, with alpha = roughness²: how
// densely they face the half vector, at cos θ = N·H from the surface's normal.
float ggxDistribution(float nDotH, float alpha) {
    const float alphaSquared = alpha * alpha;
    const float denominator = nDotH * nDotH * (alphaSquared - 1.0) + 1.0;
    return alphaSquared / (kPi * denominator * denominator);
}

// The height-correlated Smith masking-shadowing term divided by 4 N·L N·V, which the specular
// BRDF has in its denominator.
float smithVisibility(float nDotL, float nDotV, float alpha) {
    const float alphaSquared = alpha * alpha;
    const float towardsView = nDotL * sqrt(nDotV * nDotV * (1.0 - alphaSquared) + alphaSquared);
    const float towardsLight = nDotV * sqrt(nDotL * nDotL * (1.0 - alphaSquared) + alphaSquared);
    return 0.5 / (towardsView + towardsLight);
}

// The factor Schlick's approximation of Fresnel reflectance gives 1 − F0: from 0 at normal
// incidence to 1 at grazing.
float schlickWeight(float vDotH) {
    return pow(1.0 - vDotH, 5.0);
}

// Schlick's approximation of Fresnel reflectance: f0 at normal incidence, rising to 1 at grazing.
float3 schlickFresnel(float3 f0, float vDotH) {
    return f0 + (1.0 - f0) * schlickWeight(vDotH);
}

#endif // REAL_RENDER_SHADERS_BRDF_HLSL
