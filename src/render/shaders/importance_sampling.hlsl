#ifndef REAL_RENDER_SHADERS_IMPORTANCE_SAMPLING_HLSL
#define REAL_RENDER_SHADERS_IMPORTANCE_SAMPLING_HLSL

// Directions drawn so that an integral over the hemisphere is estimated from few of them: where
// the integrand is large, more are drawn. The BRDF lookup table and the environment's prefiltering
// share them (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md).
// tests/shading_reference.hpp draws the same on the CPU.

#include "brdf.hlsl"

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

// A direction drawn with probability density cos θ / π, θ its angle from the normal, in the space
// where the normal is +Z.
float3 importanceSampleCosine(float2 xi) {
    const float phi = 2.0 * kPi * xi.x;
    const float cosTheta = sqrt(1.0 - xi.y);
    const float sinTheta = sqrt(xi.y);
    return float3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
}

// Turns a direction from the space where the normal is +Z into the space the normal is given in.
// Which way the other two axes point around the normal does not matter to the integrals here.
float3 aroundNormal(float3 direction, float3 normal) {
    const float3 up = abs(normal.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 tangent = normalize(cross(up, normal));
    const float3 bitangent = cross(normal, tangent);
    return direction.x * tangent + direction.y * bitangent + direction.z * normal;
}

#endif // REAL_RENDER_SHADERS_IMPORTANCE_SAMPLING_HLSL
