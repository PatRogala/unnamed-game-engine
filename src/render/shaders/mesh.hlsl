// Draws a frame's drawables: each one's mesh through the camera
// (docs/adr/0014-camera-and-transforms-on-the-gpu.md), in its material's base colour times its
// base colour texture (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md), shaded with
// glTF's metallic-roughness BRDF, lit by the frame's directional light and either its ambient light
// or its environment in physical units, plus the light the material gives off itself, and exposed
// by the camera (docs/adr/0026-physically-based-shading-in-physical-light-units.md,
// docs/adr/0029-image-based-lighting-from-an-hdr-environment.md), with each pixel facing the
// way the material's normal texture says (docs/adr/0027-mikktspace-for-tangents.md), in the
// directional light's shadow (docs/adr/0028-directional-light-shadows.md), a back face of a
// double-sided material lit as if it faced the other way, and a cut-out material left out where its
// coverage is below its cutoff and a transparent one blended by its coverage
// (docs/adr/0030-cut-out-and-transparent-materials.md); and the same meshes, other than transparent
// ones, into each cascade's shadow map, cut-outs in their cut shape; and, when picking, every
// drawable's object ID into the ID target; and selected drawables into the selection mask. There is
// no input layout: the vertex shader reads its vertex from the mesh's structured buffer, which it
// finds in the descriptor heap at the index the renderer passes as a root constant, and the pixel
// shader finds its textures the same way.
//
// The scene's pixel shader is compiled three times: as it is for opaque materials, with CUTOUT
// defined for cut-out ones, and with TRANSPARENT defined for transparent ones. Only the second
// discards pixels, since a pixel shader that may discard stops the GPU testing depth before it
// runs; only the third writes the coverage as alpha.

#include "brdf.hlsl"

// Must match real::render::Vertex byte for byte; a structured buffer packs it tightly, 48 bytes.
struct Vertex {
    float3 position; // the mesh's local space
    float3 normal;   // the mesh's local space, one unit long
    float2 uv;       // (0, 0) is the texture's top left
    // xyz: the direction of increasing u, in the mesh's local space; w: +1 or -1, the sign that
    // makes cross(normal, xyz) × w point up the texture.
    float4 tangent;
};

// The root constants, set once per draw. Must match DrawConstants in renderer.cpp byte for byte.
struct DrawConstants {
    // Column-major is DXC's default, written out because the renderer relies on it: each column
    // takes one 16-byte row, which is how glm::mat4 is laid out, so the matrix is copied without
    // transposing it (docs/math-conventions.md).
    column_major float4x4 clipFromLocal;
    // The drawable's transform, its bottom row (0, 0, 0, 1) left out: each row takes one 16-byte
    // row. Normals are turned by its cofactor matrix, worked out from it in the vertex shader.
    row_major float3x4 worldFromLocal;
    // The material's base colour, linear.
    float4 baseColor;
    // Where the mesh's vertex buffer view is in the descriptor heap.
    uint vertexBufferIndex;
    // Where the material's base colour texture's view is in the descriptor heap. A material
    // without a texture gets a 1x1 white one, so there is always one to sample.
    uint baseColorTextureIndex;
    // The material's factors, from 0 to 1.
    float metallic;
    float roughness;
    // Where the material's metallic-roughness texture's view is, or the white one's: roughness in
    // green, metallic in blue, linear.
    uint metallicRoughnessTextureIndex;
    // Where the material's emissive texture's view is, or the white one's: sRGB colour.
    uint emissiveTextureIndex;
    // Where the material's occlusion texture's view is, or the white one's: occlusion in red,
    // linear.
    uint occlusionTextureIndex;
    // How far the occlusion texture darkens the ambient light, from 0 to 1.
    float occlusionStrength;
    // The material's emissive luminance, in nits, linear. It starts a 16-byte row of its own.
    float3 emissive;
    // Multiplies the normal texture's x and y.
    float normalScale;
    // Where the material's normal texture's view is, or the flat normal one's: the direction the
    // surface faces in tangent space, each channel mapped from -1 to 1 onto 0 to 1, linear.
    uint normalTextureIndex;
    // The coverage below which a cut-out material's pixels are discarded, from 0 to 1. Read only by
    // the cut-out pixel shaders.
    float alphaCutoff;
    // What picking answers for the drawable's pixels; 0 means none. Read only by the pick pixel
    // shaders.
    uint objectId;
};

// How many cascades the view is split into. Must match real::render::kCascadeCount.
static const uint kCascadeCount = 4;

// The frame's constant buffer, set once per frame. Must match FrameConstants in renderer.cpp byte
// for byte. Constant-buffer packing starts each matrix of the array on a 16-byte row and gives each
// column one; each float4 fills a row, each float3 shares its row with the scalar that follows it,
// and each colour fills a row whose w is unused.
struct FrameConstants {
    // Map world space to each cascade's shadow map's clip space, nearest cascade first:
    // orthographic, so w is 1, and reversed-Z, so a depth nearer the light is greater
    // (docs/adr/0028-directional-light-shadows.md).
    column_major float4x4 shadowClipFromWorld[kCascadeCount];
    // How far in front of the camera, in metres, each cascade reaches, nearest first; the last is
    // the shadow distance.
    float4 cascadeEnds;
    // How far, in metres, the point looked up in each cascade's shadow map is moved along the
    // mesh's normal: its normal offset in texels times the size of its texels.
    float4 cascadeNormalOffsets;
    // World space, one unit long: the opposite of the way the light travels.
    float3 towardsLight;
    // The camera's exposure as a multiplier, 1 / (1.2 × 2^EV100).
    float exposure;
    // Linear, in lux: the light's tint times its illuminance.
    float4 lightIlluminance;
    // Linear, in nits: the ambient light a surface facing straight up sees, and one facing
    // straight down.
    float4 skyLuminance;
    float4 groundLuminance;
    // World space, in metres.
    float3 cameraPosition;
    // Whether each pixel a cascade covers is tinted with that cascade's colour: 1 if so, 0 if not.
    uint tintCascades;
    // World space, one unit long: the way the camera looks.
    float3 cameraForward;
    // Whether the cascades' shadow maps were drawn this frame: 1 if they were, 0 if not.
    uint shadowsEnabled;
    // Where the view of the shadow maps' array, one layer per cascade, is in the descriptor heap.
    uint shadowMapIndex;
    // The spacing of the 3 × 3 grid of shadow map comparisons, in texture coordinates.
    float shadowFilterSpacing;
    // Where the view of the BRDF lookup table is in the descriptor heap.
    uint brdfLookupTableIndex;
    // Whether the environment lights the frame instead of the hemisphere ambient light: 1 if it
    // does, 0 if not. The three below are set only if it does.
    uint environmentLights;
    // Where the cube views of the environment's specular and irradiance cubemaps are in the
    // descriptor heap.
    uint environmentSpecularIndex;
    uint environmentIrradianceIndex;
    // The cosine and the sine of the environment's yaw. A float2 shares the row it starts in, as
    // long as it fits there.
    float2 environmentYaw;
};

ConstantBuffer<DrawConstants> draw : register(b0);
ConstantBuffer<FrameConstants> frame : register(b1);
// The root signature's static samplers. The first is linear between texels and mip levels, 8x
// anisotropic, repeating outside 0 to 1. The second compares the four shadow map texels around a
// point with a depth, with GREATER_EQUAL for reversed-Z, blends the four results bilinearly, and
// counts a point outside the map as lit. The third is linear between texels and mip levels,
// clamped to the edge texels.
SamplerState textureSampler : register(s0);
SamplerComparisonState shadowSampler : register(s1);
SamplerState clampedSampler : register(s2);

// What the vertex shader hands the rasterizer.
struct Interpolated {
    float4 position : SV_Position;
    // World space, in metres.
    float3 worldPosition : POSITION;
    // World space; no longer one unit long once interpolated across a triangle.
    float3 worldNormal : NORMAL;
    // xyz in world space, neither one unit long nor quite perpendicular to the normal once
    // interpolated; w the bitangent's sign in world space.
    float4 worldTangent : TANGENT;
    float2 uv : TEXCOORD;
};

// The sign of the determinant of the transform's upper 3x3: -1 if it mirrors, +1 if it does not.
float mirroring(float3x3 rotationScale) {
    return sign(dot(rotationScale[0], cross(rotationScale[1], rotationScale[2])));
}

// Turns a normal from local to world space so that it stays perpendicular to its surface when the
// transform scales unevenly. That takes the inverse transpose of the transform's upper 3x3; its
// cofactor matrix is the same times the determinant, and the length does not matter, since the
// pixel shader normalizes it. Rows r0, r1, r2 have the cofactor rows r1×r2, r2×r0, r0×r1. The
// determinant's sign keeps the normal pointing out of a mirrored surface.
float3 worldNormalFromLocal(float3x3 rotationScale, float3 normal) {
    const float3x3 cofactor = float3x3(cross(rotationScale[1], rotationScale[2]),
                                       cross(rotationScale[2], rotationScale[0]),
                                       cross(rotationScale[0], rotationScale[1]));
    return mul(cofactor, normal) * mirroring(rotationScale);
}

// Turns a tangent from local to world space. Its direction lies along the surface, so the
// transform's upper 3x3 turns it as it turns the surface. The bitangent is a cross product, which
// a mirror turns the other way from everything else, so a mirroring transform flips its sign too.
float4 worldTangentFromLocal(float3x3 rotationScale, float4 tangent) {
    return float4(mul(rotationScale, tangent.xyz), tangent.w * mirroring(rotationScale));
}

// The draw is indexed and starts at vertex 0, so SV_VertexID is the index value itself.
Interpolated vertexMain(uint vertexId : SV_VertexID) {
    const StructuredBuffer<Vertex> vertices = ResourceDescriptorHeap[draw.vertexBufferIndex];
    const Vertex vertex = vertices[vertexId];

    Interpolated output;
    output.position = mul(draw.clipFromLocal, float4(vertex.position, 1.0));
    output.worldPosition = mul(draw.worldFromLocal, float4(vertex.position, 1.0));
    const float3x3 rotationScale = (float3x3)draw.worldFromLocal;
    output.worldNormal = worldNormalFromLocal(rotationScale, vertex.normal);
    output.worldTangent = worldTangentFromLocal(rotationScale, vertex.tangent);
    output.uv = vertex.uv;
    return output;
}

// The base colour at a point of the surface: the material's times its texture's, sampled at the
// mesh's texture coordinates. Its alpha is the surface's coverage (see "coverage" in CONTEXT.md).
float4 baseColorAt(float2 uv) {
    const Texture2D<float4> baseColorTexture = ResourceDescriptorHeap[draw.baseColorTextureIndex];
    return draw.baseColor * baseColorTexture.Sample(textureSampler, uv);
}

// What the shadow vertex shader hands the rasterizer: the texture coordinates are read only by the
// cut-out shadow pixel shader.
struct ShadowInterpolated {
    float4 position : SV_Position;
    float2 uv : TEXCOORD;
};

// Draws a mesh into a cascade's shadow map, into the ID target when picking, or into the selection
// mask. The renderer passes the cascade's shadowClipFromWorld, or the camera's clip-from-world
// matrix, × the drawable's transform as its clipFromLocal, and its material's base colour, base
// colour texture and alpha cutoff for the cut-out pixel shaders, and when picking its object ID;
// the draw constants' other values are not set. A shadow pipeline that ignores coverage has no
// pixel shader and writes depth only.
ShadowInterpolated shadowVertexMain(uint vertexId : SV_VertexID) {
    const StructuredBuffer<Vertex> vertices = ResourceDescriptorHeap[draw.vertexBufferIndex];
    const Vertex vertex = vertices[vertexId];
    ShadowInterpolated output;
    output.position = mul(draw.clipFromLocal, float4(vertex.position, 1.0));
    output.uv = vertex.uv;
    return output;
}

// Leaves a cut-out material's pixels out of the shadow map where its coverage is below its cutoff,
// as the scene's cut-out pixel shader leaves them out of the scene, so that it casts a shadow in
// its cut shape.
void shadowCutoutPixelMain(ShadowInterpolated input) {
    if (baseColorAt(input.uv).a < draw.alphaCutoff) {
        discard;
    }
}

// Writes the drawable's object ID into the ID target, for picking (see FrameDesc::pick in
// renderer.hpp). Compiled with CUTOUT, it first leaves a cut-out material's pixels out where its
// coverage is below its cutoff, as the scene does, so that a click through a hole picks what lies
// behind it. Without, it ignores coverage, so that a transparent drawable is picked wherever it is
// drawn at all.
uint pickPixelMain(ShadowInterpolated input) : SV_Target {
#ifdef CUTOUT
    if (baseColorAt(input.uv).a < draw.alphaCutoff) {
        discard;
    }
#endif
    return draw.objectId;
}

// Marks the selected drawable's pixels in the selection mask, for the outline pass (see
// FrameDesc::drawables in renderer.hpp). Compiled with CUTOUT, it leaves out a cut-out material's
// pixels where its coverage is below its cutoff, so that the outline follows the cut shape.
float selectionMaskPixelMain(ShadowInterpolated input) : SV_Target {
#ifdef CUTOUT
    if (baseColorAt(input.uv).a < draw.alphaCutoff) {
        discard;
    }
#endif
    return 1.0;
}

// The BRDF is glTF 2.0's metallic-roughness model, as its Appendix B describes it; brdf.hlsl holds
// its specular part. tests/shading_reference.hpp computes the same on the CPU for the tests to
// check against.

// At a roughness of 0, GGX is infinitely sharp: 0 / 0 where N·H = 1. Filament clamps to the same
// value (for 16-bit floats in its case); here it only keeps the highlight finite, and a light
// without size makes a highlight this sharp already a point.
static const float kMinRoughness = 0.045;
// The specular colour of every dielectric, 4 % reflected at normal incidence.
static const float3 kDielectricF0 = float3(0.04, 0.04, 0.04);

// The diffuse part of the surface's BRDF: Lambert, the light it scatters equally in every
// direction. Its own function, so that another diffuse model can be compared against it later.
float3 diffuseBrdf(float3 diffuseColor) {
    return diffuseColor / kPi;
}

// The fraction of a uniform environment's light a surface reflects as specular, integrated over
// the GGX lobe: F0 × scale + bias, with the scale and the bias looked up in the BRDF lookup table
// at (N·V, roughness), filtered bilinearly between its texels' centres and clamped at its edges
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md).
float3 environmentBrdf(float3 f0, float roughness, float nDotV) {
    const Texture2D<float2> table = ResourceDescriptorHeap[frame.brdfLookupTableIndex];
    const float2 scaleBias = table.SampleLevel(clampedSampler, float2(nDotV, roughness), 0.0);
    return f0 * scaleBias.x + scaleBias.y;
}

// The way the surface faces at the pixel, in world space: the normal texture's direction, which is
// in tangent space, turned into world space by vertexNormal, the interpolated normal made one unit
// long again, and the interpolated tangent and bitangent. The
// tangent is made perpendicular to the normal again (Gram-Schmidt) before the bitangent is worked
// out from the two. A tangent that interpolates to lie along the normal gives no axes, and the
// normal is then used as it is, so that bad data cannot make the result NaN. On a back face,
// vertexNormal is already flipped, and the tangent and the bitangent's sign are flipped with it, so
// that the whole tangent frame turns over: the result is the front face's normal flipped, and a
// bump that stands out of the front is a dent seen from behind.
float3 shadingNormal(Interpolated input, float3 vertexNormal, bool isFrontFace) {
    const Texture2D<float4> normalTexture = ResourceDescriptorHeap[draw.normalTextureIndex];
    // Sampled before the branch below, as sampling needs its neighbours' texture coordinates.
    float3 tangentSpaceNormal = normalTexture.Sample(textureSampler, input.uv).xyz * 2.0 - 1.0;
    tangentSpaceNormal.xy *= draw.normalScale;

    const float4 worldTangent = isFrontFace ? input.worldTangent : -input.worldTangent;
    const float3 alongSurface =
        worldTangent.xyz - vertexNormal * dot(vertexNormal, worldTangent.xyz);
    const float lengthSquared = dot(alongSurface, alongSurface);
    if (lengthSquared < 1e-12) {
        return vertexNormal;
    }
    const float3 tangent = alongSurface * rsqrt(lengthSquared);
    const float3 bitangent =
        cross(vertexNormal, tangent) * (worldTangent.w < 0.0 ? -1.0 : 1.0);
    return normalize(tangentSpaceNormal.x * tangent + tangentSpaceNormal.y * bitangent +
                     tangentSpaceNormal.z * vertexNormal);
}

// The hemisphere ambient light's luminance seen looking along a direction. Tilted θ from straight
// up, a surface gets (1 + cos θ) / 2 of its light from the sky and the rest from the ground, so
// blending by y × 0.5 + 0.5 is exact for a sky and a ground that are each uniform.
float3 hemisphereLuminance(float3 direction) {
    return lerp(frame.groundLuminance.rgb, frame.skyLuminance.rgb, direction.y * 0.5 + 0.5);
}

// The roughness the specular cubemap's least detailed level is prefiltered for is 1, and each level
// stands for a fifth of it (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md). Must be
// real::render::detail::kEnvironmentSpecularMipCount − 1.
static const float kSpecularLevelPerRoughness = 5.0;

// The direction to sample the environment's cubemaps in to see what the turned environment shows
// along a direction in world space: the direction turned back by the yaw, as the background pass
// turns it (src/render/shaders/background.hlsl).
float3 environmentDirection(float3 direction) {
    const float c = frame.environmentYaw.x;
    const float s = frame.environmentYaw.y;
    return float3(c * direction.x - s * direction.z, direction.y, s * direction.x + c * direction.z);
}

// The illuminance in lux the environment gives a surface facing along a direction in world space.
float3 environmentIrradiance(float3 direction) {
    const TextureCube<float4> irradiance = ResourceDescriptorHeap[frame.environmentIrradianceIndex];
    return irradiance.SampleLevel(clampedSampler, environmentDirection(direction), 0.0).rgb;
}

// The environment's luminance along a direction in world space, averaged over the GGX lobe of the
// given roughness: the specular cubemap's level roughness × 5, blended linearly between the two
// levels nearest it as well as between texels.
float3 environmentSpecular(float3 direction, float roughness) {
    const TextureCube<float4> specular = ResourceDescriptorHeap[frame.environmentSpecularIndex];
    return specular
        .SampleLevel(clampedSampler, environmentDirection(direction),
                     roughness * kSpecularLevelPerRoughness)
        .rgb;
}

// Means that no cascade covers a point.
static const uint kNoCascade = kCascadeCount;

// Which cascade covers a point: the nearest whose slice of the view holds the point's distance in
// front of the camera, measured along its line of sight. kNoCascade with shadows off and beyond the
// shadow distance. Each cascade's far end is the next one's near end, so the cascade is the number
// of far ends the point lies beyond.
uint cascadeAt(float3 worldPosition) {
    const float depth = dot(worldPosition - frame.cameraPosition, frame.cameraForward);
    if (frame.shadowsEnabled == 0 || depth > frame.cascadeEnds.w) {
        return kNoCascade;
    }
    return (uint)dot(float3(depth > frame.cascadeEnds.xyz), float3(1.0, 1.0, 1.0));
}

// How much of the directional light reaches a point in the given cascade: 1 where nothing blocks
// it, 0 where the cascade's shadow map records something nearer the light, and in between across a
// shadow's edge. With no cascade every point is lit; outside the map's sides the comparison
// sampler's border leaves it lit too. Cascades are not blended across their edges.
//
// The point looked up is first moved off its surface along the mesh's normal, which is the
// surface's true facing rather than the normal texture's bumps (shadow acne, CONTEXT.md), by about
// the size of one of the cascade's texels. Where the light grazes the surface, depth in the shadow
// map changes fastest across it, and a move off it takes the point the furthest towards the light,
// so the offset helps most where acne is worst. The result is the average of a 3 × 3 grid of
// comparisons around the point (percentage-closer filtering), each already the bilinear blend of
// four (docs/adr/0028-directional-light-shadows.md).
float shadow(float3 worldPosition, float3 vertexNormal, uint cascade) {
    if (cascade == kNoCascade) {
        return 1.0;
    }
    const float3 lookedUp = worldPosition + vertexNormal * frame.cascadeNormalOffsets[cascade];
    // Orthographic, so w is 1 and needs no division. Clip-space +y points up the map, but texture
    // coordinates run down it.
    const float4 clip = mul(frame.shadowClipFromWorld[cascade], float4(lookedUp, 1.0));
    const float2 uv = clip.xy * float2(0.5, -0.5) + 0.5;
    const Texture2DArray<float> shadowMaps = ResourceDescriptorHeap[frame.shadowMapIndex];
    float lit = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y) {
        [unroll] for (int x = -1; x <= 1; ++x) {
            const float2 offset = float2(x, y) * frame.shadowFilterSpacing;
            lit += shadowMaps.SampleCmpLevelZero(shadowSampler, float3(uv + offset, cascade),
                                                 clip.z);
        }
    }
    return lit / 9.0;
}

// The colour each cascade tints the pixels it covers when FrameConstants::tintCascades is set,
// nearest first: red, green, blue, yellow. Each keeps one or two channels whole and cuts the others
// to a quarter, so that a pixel's colour tells its cascade apart even in shadow.
static const float3 kCascadeTints[kCascadeCount] = {
    float3(1.0, 0.25, 0.25),
    float3(0.25, 1.0, 0.25),
    float3(0.25, 0.25, 1.0),
    float3(1.0, 1.0, 0.25),
};

// The directional light, in lux, and the hemisphere ambient light or the environment, in nits,
// shaded with the metallic-roughness BRDF; FrameDesc's comment in renderer.hpp gives the whole
// formula. Light arriving with the same luminance L from the whole hemisphere above a surface gives
// it an illuminance of π × L, which the Lambert BRDF's 1/π cancels, so the hemisphere's diffuse
// term is diffuseColor × L. The environment's irradiance cubemap holds that illuminance itself, so
// its diffuse term is diffuseColor × irradiance / π. Either specular term looks the light up in
// the direction of the mirror reflection, the environment's averaged over the lobe of the
// surface's roughness, and scales it by the environment BRDF, the split sum's lookup table: two
// integrals estimated apart, whose product is close to the integral of theirs.
// Occlusion darkens both ambient terms, as glTF asks, but not the directional light: it stands for
// how much of the sky and the ground a point sees, and a directional light comes from one way only,
// where the shadow map hides it instead. Shadows darken only the directional light. The light the
// material gives off is added last; it is a luminance in nits already, so it needs no BRDF.
//
// The result is exposed before it is written (pre-exposure), so the high dynamic range target
// holds small values that fit its 16-bit floats; the tone map pass then turns them into the back
// buffer's colours. An opaque or cut-out pixel writes an alpha of 1: the target is cleared to an
// alpha of 0, and the tone map pass shows the clear colour where nothing was drawn. Compiled with
// CUTOUT, it first discards the pixel if the coverage is below the material's cutoff. Compiled with
// TRANSPARENT, it writes the coverage as alpha instead, and the pipeline's blend multiplies the
// whole colour by it and adds what is behind times 1 − coverage; the target's alpha gathers how
// much of the pixel is covered the same way. Otherwise coverage is ignored.
// Only a double-sided material's pipeline draws back faces; each is shaded with its mesh's normal
// flipped, and everything worked out from it with it: the normal texture's direction, the shadow's
// normal offset, and the lighting.
// The base colour and emissive textures' sRGB views decode their texels to linear before they are
// filtered; the metallic-roughness, occlusion and normal textures' views leave them as they are.
float4 pixelMain(Interpolated input, bool isFrontFace : SV_IsFrontFace) : SV_Target {
    const float4 baseColor = baseColorAt(input.uv);
#ifdef CUTOUT
    if (baseColor.a < draw.alphaCutoff) {
        discard;
    }
#endif
    const Texture2D<float4> metallicRoughnessTexture =
        ResourceDescriptorHeap[draw.metallicRoughnessTextureIndex];
    const float4 metallicRoughness = metallicRoughnessTexture.Sample(textureSampler, input.uv);
    const float metallic = saturate(draw.metallic * metallicRoughness.b);
    const float roughness = clamp(draw.roughness * metallicRoughness.g, kMinRoughness, 1.0);
    const float alpha = roughness * roughness;

    const float3 diffuseColor = baseColor.rgb * (1.0 - metallic);
    const float3 f0 = lerp(kDielectricF0, baseColor.rgb, metallic);

    const float3 vertexNormal = normalize(input.worldNormal) * (isFrontFace ? 1.0 : -1.0);
    const float3 normal = shadingNormal(input, vertexNormal, isFrontFace);
    const float3 towardsView = normalize(frame.cameraPosition - input.worldPosition);
    // A normal interpolated across a curved surface can face slightly away from a camera that
    // still sees the triangle; a small floor keeps the visibility term finite there.
    const float nDotV = max(dot(normal, towardsView), 1e-4);

    const uint cascade = cascadeAt(input.worldPosition);
    float3 direct = float3(0.0, 0.0, 0.0);
    const float nDotL = dot(normal, frame.towardsLight);
    if (nDotL > 0.0) {
        const float3 halfVector = normalize(towardsView + frame.towardsLight);
        const float nDotH = saturate(dot(normal, halfVector));
        const float vDotH = saturate(dot(towardsView, halfVector));
        const float3 fresnel = schlickFresnel(f0, vDotH);
        const float3 diffuse = (1.0 - fresnel) * diffuseBrdf(diffuseColor);
        const float3 specular =
            fresnel * ggxDistribution(nDotH, alpha) * smithVisibility(nDotL, nDotV, alpha);
        direct = (diffuse + specular) * frame.lightIlluminance.rgb * nDotL *
                 shadow(input.worldPosition, vertexNormal, cascade);
    }

    const float3 reflected = reflect(-towardsView, normal);
    const Texture2D<float4> occlusionTexture = ResourceDescriptorHeap[draw.occlusionTextureIndex];
    const float occlusion =
        lerp(1.0, occlusionTexture.Sample(textureSampler, input.uv).r, draw.occlusionStrength);
    const float3 specularShare = environmentBrdf(f0, roughness, nDotV);
    float3 ambient;
    if (frame.environmentLights != 0) {
        ambient = diffuseColor * environmentIrradiance(normal) / kPi +
                  environmentSpecular(reflected, roughness) * specularShare;
    } else {
        ambient = diffuseColor * hemisphereLuminance(normal) +
                  hemisphereLuminance(reflected) * specularShare;
    }
    ambient *= occlusion;

    const Texture2D<float4> emissiveTexture = ResourceDescriptorHeap[draw.emissiveTextureIndex];
    const float3 emitted = draw.emissive * emissiveTexture.Sample(textureSampler, input.uv).rgb;

    float3 color = direct + ambient + emitted;
    if (frame.tintCascades != 0 && cascade != kNoCascade) {
        color *= kCascadeTints[cascade];
    }
#ifdef TRANSPARENT
    return float4(color * frame.exposure, baseColor.a);
#else
    return float4(color * frame.exposure, 1.0);
#endif
}
