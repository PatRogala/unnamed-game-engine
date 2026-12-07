// Fills the BRDF lookup table of the split-sum approximation
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md): for each texel, with N·V and
// roughness at its centre, the specular BRDF's response to a uniform white environment, split
// into the scale and the bias it applies to F0:
//
//   ∫ D × Vis × F × N·L dL = F0 × ∫ D × Vis × (1 − Fc) × N·L dL + ∫ D × Vis × Fc × N·L dL
//
// with Fc = (1 − V·H)^5, Schlick's weight. Integrated over the hemisphere by importance sampling
// GGX's half vectors with a Hammersley sequence: Brian Karis, "Real Shading in Unreal Engine 4",
// SIGGRAPH 2013. tests/shading_reference.hpp integrates the same way on the CPU.

#include "brdf.hlsl"

// The root constants. Must match BrdfLookupTableConstants in renderer.cpp byte for byte.
struct BrdfLookupTableConstants {
    // Where the unordered-access view of the table is in the descriptor heap.
    uint tableIndex;
};

ConstantBuffer<BrdfLookupTableConstants> constants : register(b0);

// How many half vectors each texel's integral is estimated from. Must match kBrdfSampleCount in
// tests/shading_reference.hpp.
static const uint kSampleCount = 1024;

// The i-th of count points of the Hammersley set, spread evenly over the unit square.
float2 hammersley(uint i, uint count) {
    // Reversing the bits mirrors i's binary digits about the point: the van der Corput sequence.
    return float2(float(i) / float(count), float(reversebits(i)) * 2.3283064365386963e-10);
}

// A half vector drawn with probability density D(N·H) × N·H, in the space where the normal is
// +Z.
float3 importanceSampleGgx(float2 xi, float alpha) {
    const float phi = 2.0 * kPi * xi.x;
    const float alphaSquared = alpha * alpha;
    const float cosTheta = sqrt((1.0 - xi.y) / (1.0 + (alphaSquared - 1.0) * xi.y));
    // Where alpha is tiny, rounding can leave cos θ a little above 1; sin θ is then 0, not NaN.
    const float sinTheta = sqrt(saturate(1.0 - cosTheta * cosTheta));
    return float3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
}

// One thread per texel: the table's width runs over N·V and its height over roughness, each from
// 0 to 1, sampled at the texels' centres.
[numthreads(8, 8, 1)]
void computeMain(uint3 texel : SV_DispatchThreadID) {
    const RWTexture2D<float2> table = ResourceDescriptorHeap[constants.tableIndex];
    uint width;
    uint height;
    table.GetDimensions(width, height);
    const float nDotV = (float(texel.x) + 0.5) / float(width);
    const float roughness = (float(texel.y) + 0.5) / float(height);
    const float alpha = roughness * roughness;

    // Only the angle between V and N matters, so V lies in the plane of +X and +Z.
    const float3 towardsView = float3(sqrt(1.0 - nDotV * nDotV), 0.0, nDotV);
    float scale = 0.0;
    float bias = 0.0;
    for (uint i = 0; i < kSampleCount; ++i) {
        const float3 halfVector = importanceSampleGgx(hammersley(i, kSampleCount), alpha);
        const float3 towardsLight = 2.0 * dot(towardsView, halfVector) * halfVector - towardsView;
        const float nDotL = saturate(towardsLight.z);
        if (nDotL > 0.0) {
            const float nDotH = saturate(halfVector.z);
            const float vDotH = saturate(dot(towardsView, halfVector));
            // D × Vis × N·L divided by the sample's density over L, D × N·H / (4 V·H): D cancels.
            const float weight = smithVisibility(nDotL, nDotV, alpha) * 4.0 * vDotH * nDotL / nDotH;
            const float fresnel = schlickWeight(vDotH);
            scale += (1.0 - fresnel) * weight;
            bias += fresnel * weight;
        }
    }
    table[texel.xy] = float2(scale, bias) / float(kSampleCount);
}
