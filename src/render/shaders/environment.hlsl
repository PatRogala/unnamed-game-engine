// Turns an equirectangular panorama into the cubemaps an environment holds
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md), one entry point per pass, each
// one thread per texel of the mip level it writes, in all six faces at once:
//
//   panoramaToCubeMain  the source cubemap's most detailed level, sampled from the panorama
//   downsampleMain      each further level of the source, the average of the 2 × 2 texels above
//   copyMain            the specular cubemap's most detailed level, copied from the source's level
//                       of the same size, for roughness 0
//   specularMain        each further specular level, the source prefiltered with GGX
//   irradianceMain      the irradiance cubemap, the source convolved with a cosine
//
// Every value is a luminance in nits, linear RGB, except the irradiance cubemap's, which is an
// illuminance in lux: a uniform environment of L nits gives π × L.
//
// Cube faces and the directions their texels see follow Direct3D's convention, which sampling a
// TextureCube with a direction also follows. Faces are array slices 0 to 5: +X, −X, +Y, −Y, +Z, −Z.
// With s and t running from −1 at a face's left and top edges to +1 at its right and bottom ones,
// a texel at (s, t) sees
//
//   +X: ( 1, −t, −s)   −X: (−1, −t,  s)
//   +Y: ( s,  1,  t)   −Y: ( s, −1, −t)
//   +Z: ( s, −t,  1)   −Z: (−s, −t, −1)
//
// so that sampling the cubemaps with a direction in world space finds what the environment shows
// in that direction. The panorama's own mapping is set out in docs/math-conventions.md.

#include "brdf.hlsl"
#include "importance_sampling.hlsl"

// The root constants. Must match EnvironmentConstants in renderer.cpp byte for byte.
struct EnvironmentConstants {
    // Where the view the pass reads is in the descriptor heap: the panorama's, a level of the
    // source cubemap's as an unordered-access view, or the whole source cubemap's.
    uint sourceIndex;
    // Where the unordered-access view of the level the pass writes is in the descriptor heap.
    uint destinationIndex;
    // The roughness the specular level is prefiltered for.
    float roughness;
};

ConstantBuffer<EnvironmentConstants> constants : register(b0);

// Linear between texels and mip levels; repeating across the panorama's left and right edges,
// which meet behind the viewer, and clamped at its top and bottom ones, the poles. Cubemaps are
// filtered across their faces' edges whatever the address mode.
SamplerState environmentSampler : register(s0);

// How many directions each texel of the prefiltered cubemaps is estimated from.
static const uint kSpecularSampleCount = 256;
static const uint kIrradianceSampleCount = 1024;

// The direction the texel of a cubemap of the given size sees, through its centre, one unit long.
float3 texelDirection(uint3 texel, uint size) {
    const float2 position = (float2(texel.xy) + 0.5) / float(size) * 2.0 - 1.0;
    const float s = position.x;
    const float t = position.y;
    float3 direction;
    switch (texel.z) {
    case 0:
        direction = float3(1.0, -t, -s);
        break;
    case 1:
        direction = float3(-1.0, -t, s);
        break;
    case 2:
        direction = float3(s, 1.0, t);
        break;
    case 3:
        direction = float3(s, -1.0, -t);
        break;
    case 4:
        direction = float3(s, -t, 1.0);
        break;
    default:
        direction = float3(-s, -t, -1.0);
        break;
    }
    return normalize(direction);
}

// Where on the panorama a direction is seen, from (0, 0) at its top left to (1, 1) at its bottom
// right (docs/math-conventions.md): u turns about +Y from +Z at 0 through +X at 0.25, −Z at 0.5
// and −X at 0.75; v runs from +Y at the top to −Y at the bottom.
float2 panoramaPosition(float3 direction) {
    const float u = 0.5 + atan2(direction.x, -direction.z) / (2.0 * kPi);
    const float v = acos(clamp(direction.y, -1.0, 1.0)) / kPi;
    return float2(u, v);
}

// Whether the thread's texel lies outside the level, which is smaller than one thread group in
// its least detailed levels.
bool outside(uint3 texel, RWTexture2DArray<float4> level) {
    uint width;
    uint height;
    uint faces;
    level.GetDimensions(width, height, faces);
    return texel.x >= width || texel.y >= height;
}

uint levelSize(RWTexture2DArray<float4> level) {
    uint width;
    uint height;
    uint faces;
    level.GetDimensions(width, height, faces);
    return width;
}

[numthreads(8, 8, 1)]
void panoramaToCubeMain(uint3 texel : SV_DispatchThreadID) {
    const Texture2D<float4> panorama = ResourceDescriptorHeap[constants.sourceIndex];
    const RWTexture2DArray<float4> cube = ResourceDescriptorHeap[constants.destinationIndex];
    if (outside(texel, cube)) {
        return;
    }
    const float2 position = panoramaPosition(texelDirection(texel, levelSize(cube)));
    cube[texel] = float4(panorama.SampleLevel(environmentSampler, position, 0.0).rgb, 1.0);
}

[numthreads(8, 8, 1)]
void downsampleMain(uint3 texel : SV_DispatchThreadID) {
    const RWTexture2DArray<float4> source = ResourceDescriptorHeap[constants.sourceIndex];
    const RWTexture2DArray<float4> destination = ResourceDescriptorHeap[constants.destinationIndex];
    if (outside(texel, destination)) {
        return;
    }
    // Each level halves the one above, so the four texels cover this one exactly.
    const uint3 corner = uint3(texel.xy * 2, texel.z);
    destination[texel] = 0.25 * (source[corner] + source[corner + uint3(1, 0, 0)] +
                                 source[corner + uint3(0, 1, 0)] + source[corner + uint3(1, 1, 0)]);
}

[numthreads(8, 8, 1)]
void copyMain(uint3 texel : SV_DispatchThreadID) {
    const RWTexture2DArray<float4> source = ResourceDescriptorHeap[constants.sourceIndex];
    const RWTexture2DArray<float4> destination = ResourceDescriptorHeap[constants.destinationIndex];
    if (outside(texel, destination)) {
        return;
    }
    destination[texel] = source[texel];
}

// The mip level of the source to sample where one of sampleCount directions drawn with the given
// density stands for the solid angle 1 / (sampleCount × density): the level whose texels cover as
// much, one level less sharp, so that a bright texel is spread over the directions near it rather
// than caught by a few of them. Colbert and Křivánek, "GPU-Based Importance Sampling", GPU Gems 3,
// 2007.
float filteredLevel(TextureCube<float4> source, float density, uint sampleCount) {
    uint width;
    uint height;
    uint levels;
    source.GetDimensions(0, width, height, levels);
    const float texelSolidAngle = 4.0 * kPi / (6.0 * float(width) * float(width));
    const float sampleSolidAngle = 1.0 / (float(sampleCount) * density);
    return clamp(0.5 * log2(sampleSolidAngle / texelSolidAngle) + 1.0, 0.0, float(levels - 1));
}

// Prefilters for the split sum (Karis, "Real Shading in Unreal Engine 4", SIGGRAPH 2013): with the
// view taken to be along the normal, the average of the environment over GGX's reflected lobe,
// each direction weighted by N·L.
[numthreads(8, 8, 1)]
void specularMain(uint3 texel : SV_DispatchThreadID) {
    const TextureCube<float4> source = ResourceDescriptorHeap[constants.sourceIndex];
    const RWTexture2DArray<float4> destination = ResourceDescriptorHeap[constants.destinationIndex];
    if (outside(texel, destination)) {
        return;
    }
    const float3 normal = texelDirection(texel, levelSize(destination));
    const float alpha = constants.roughness * constants.roughness;
    float3 sum = 0.0;
    float weight = 0.0;
    for (uint i = 0; i < kSpecularSampleCount; ++i) {
        const float3 halfVector =
            aroundNormal(importanceSampleGgx(hammersley(i, kSpecularSampleCount), alpha), normal);
        const float3 towardsLight = 2.0 * dot(normal, halfVector) * halfVector - normal;
        const float nDotL = dot(normal, towardsLight);
        if (nDotL > 0.0) {
            // The density of the half vector, D × N·H, over that of L, which is 4 V·H times as
            // spread out; with V along N, V·H is N·H.
            const float density = ggxDistribution(saturate(dot(normal, halfVector)), alpha) / 4.0;
            const float level = filteredLevel(source, density, kSpecularSampleCount);
            sum += source.SampleLevel(environmentSampler, towardsLight, level).rgb * nDotL;
            weight += nDotL;
        }
    }
    // The first Hammersley point draws the half vector along the normal, so weight is above 0.
    destination[texel] = float4(sum / weight, 1.0);
}

// The illuminance on a surface facing along the texel's direction: ∫ L × max(0, N·L) dL.
[numthreads(8, 8, 1)]
void irradianceMain(uint3 texel : SV_DispatchThreadID) {
    const TextureCube<float4> source = ResourceDescriptorHeap[constants.sourceIndex];
    const RWTexture2DArray<float4> destination = ResourceDescriptorHeap[constants.destinationIndex];
    if (outside(texel, destination)) {
        return;
    }
    const float3 normal = texelDirection(texel, levelSize(destination));
    float3 sum = 0.0;
    for (uint i = 0; i < kIrradianceSampleCount; ++i) {
        const float3 local = importanceSampleCosine(hammersley(i, kIrradianceSampleCount));
        const float level = filteredLevel(source, local.z / kPi, kIrradianceSampleCount);
        sum += source.SampleLevel(environmentSampler, aroundNormal(local, normal), level).rgb;
    }
    // Each direction's N·L over its density, cos θ / π, is π.
    destination[texel] = float4(sum * kPi / float(kIrradianceSampleCount), 1.0);
}
