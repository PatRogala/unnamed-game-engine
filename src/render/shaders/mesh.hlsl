// Draws a frame's drawables: each one's mesh through the camera
// (docs/adr/0014-camera-and-transforms-on-the-gpu.md), in its material's base colour times its
// base colour texture (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md), shaded with
// glTF's metallic-roughness BRDF, lit by the frame's directional light and ambient light in
// physical units, plus the light the material gives off itself, and exposed by the camera
// (docs/adr/0026-physically-based-shading-in-physical-light-units.md). There is no input layout:
// the vertex shader reads its vertex from the mesh's structured buffer, which it finds in the
// descriptor heap at the index the renderer passes as a root constant, and the pixel shader finds
// its textures the same way.

// Must match real::render::Vertex byte for byte; a structured buffer packs it tightly, 32 bytes.
struct Vertex {
    float3 position; // the mesh's local space
    float3 normal;   // the mesh's local space, one unit long
    float2 uv;       // (0, 0) is the texture's top left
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
};

// The root constants, set once per frame. Must match FrameConstants in renderer.cpp byte for byte.
// Each colour or direction fills a 16-byte row whose w is unused; the camera's position and the
// exposure share the last row.
struct FrameConstants {
    // World space, one unit long: the opposite of the way the light travels.
    float4 towardsLight;
    // Linear, in lux: the light's tint times its illuminance.
    float4 lightIlluminance;
    // Linear, in nits: the ambient light a surface facing straight up sees, and one facing
    // straight down.
    float4 skyLuminance;
    float4 groundLuminance;
    // World space, in metres.
    float3 cameraPosition;
    // The camera's exposure as a multiplier, 1 / (1.2 × 2^EV100).
    float exposure;
};

ConstantBuffer<DrawConstants> draw : register(b0);
ConstantBuffer<FrameConstants> frame : register(b1);
// The root signature's one static sampler: linear between texels and mip levels, 8x anisotropic,
// repeating outside 0 to 1.
SamplerState textureSampler : register(s0);

// What the vertex shader hands the rasterizer.
struct Interpolated {
    float4 position : SV_Position;
    // World space, in metres.
    float3 worldPosition : POSITION;
    // World space; no longer one unit long once interpolated across a triangle.
    float3 worldNormal : NORMAL;
    float2 uv : TEXCOORD;
};

// Turns a normal from local to world space so that it stays perpendicular to its surface when the
// transform scales unevenly. That takes the inverse transpose of the transform's upper 3x3; its
// cofactor matrix is the same times the determinant, and the length does not matter, since the
// pixel shader normalizes it. Rows r0, r1, r2 have the cofactor rows r1×r2, r2×r0, r0×r1. The
// determinant's sign keeps the normal pointing out of a mirrored surface.
float3 worldNormalFromLocal(float3 normal) {
    const float3x3 rotationScale = (float3x3)draw.worldFromLocal;
    const float3x3 cofactor = float3x3(cross(rotationScale[1], rotationScale[2]),
                                       cross(rotationScale[2], rotationScale[0]),
                                       cross(rotationScale[0], rotationScale[1]));
    const float determinant = dot(rotationScale[0], cofactor[0]);
    return mul(cofactor, normal) * sign(determinant);
}

// The draw is indexed and starts at vertex 0, so SV_VertexID is the index value itself.
Interpolated vertexMain(uint vertexId : SV_VertexID) {
    const StructuredBuffer<Vertex> vertices = ResourceDescriptorHeap[draw.vertexBufferIndex];
    const Vertex vertex = vertices[vertexId];

    Interpolated output;
    output.position = mul(draw.clipFromLocal, float4(vertex.position, 1.0));
    output.worldPosition = mul(draw.worldFromLocal, float4(vertex.position, 1.0));
    output.worldNormal = worldNormalFromLocal(vertex.normal);
    output.uv = vertex.uv;
    return output;
}

static const float kPi = 3.14159265358979;

// The BRDF is glTF 2.0's metallic-roughness model, as its Appendix B describes it:
// https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#appendix-b-brdf-implementation
// tests/shading_reference.hpp computes the same on the CPU for the tests to check against.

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

// Schlick's approximation of Fresnel reflectance: f0 at normal incidence, rising to 1 at grazing.
float3 schlickFresnel(float3 f0, float vDotH) {
    return f0 + (1.0 - f0) * pow(1.0 - vDotH, 5.0);
}

// The fraction of a uniform environment's light a surface reflects as specular, integrated over
// the GGX lobe: Brian Karis's analytic fit, "Physically Based Shading on Mobile", Unreal Engine
// blog, 2014, https://www.unrealengine.com/blog/physically-based-shading-on-mobile
float3 environmentBrdf(float3 f0, float roughness, float nDotV) {
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    const float4 r = roughness * c0 + c1;
    const float a004 = min(r.x * r.x, exp2(-9.28 * nDotV)) * r.x + r.y;
    const float2 ab = float2(-1.04, 1.04) * a004 + r.zw;
    return f0 * ab.x + ab.y;
}

// The hemisphere ambient light's luminance seen looking along a direction. Tilted θ from straight
// up, a surface gets (1 + cos θ) / 2 of its light from the sky and the rest from the ground, so
// blending by y × 0.5 + 0.5 is exact for a sky and a ground that are each uniform.
float3 hemisphereLuminance(float3 direction) {
    return lerp(frame.groundLuminance.rgb, frame.skyLuminance.rgb, direction.y * 0.5 + 0.5);
}

// The directional light, in lux, and the hemisphere ambient light, in nits, shaded with the
// metallic-roughness BRDF; FrameDesc's comment in renderer.hpp gives the whole formula. Light
// arriving with the same luminance L from the whole hemisphere above a surface gives it an
// illuminance of π × L, which the Lambert BRDF's 1/π cancels, so the ambient diffuse term is
// diffuseColor × L. Its specular term looks the hemisphere up in the direction of the mirror
// reflection and scales it by the environment BRDF, which is rough but costs no lookup table.
// Occlusion darkens both ambient terms, as glTF asks, but not the directional light: it stands for
// how much of the sky and the ground a point sees, and a directional light comes from one way only,
// where shadows rather than occlusion would hide it. The light the material gives off is added
// last; it is a luminance in nits already, so it needs no BRDF.
//
// The result is exposed before it is written (pre-exposure), so the high dynamic range target
// holds small values that fit its 16-bit floats; the tone map pass then turns them into the back
// buffer's colours. Every surface is drawn opaque, so alpha is written as 1: the target is
// cleared to an alpha of 0, and the tone map pass shows the clear colour where nothing was drawn.
// The base colour and emissive textures' sRGB views decode their texels to linear before they are
// filtered; the metallic-roughness and occlusion textures' views leave them as they are.
float4 pixelMain(Interpolated input) : SV_Target {
    const Texture2D<float4> baseColorTexture = ResourceDescriptorHeap[draw.baseColorTextureIndex];
    const float4 baseColor = draw.baseColor * baseColorTexture.Sample(textureSampler, input.uv);
    const Texture2D<float4> metallicRoughnessTexture =
        ResourceDescriptorHeap[draw.metallicRoughnessTextureIndex];
    const float4 metallicRoughness = metallicRoughnessTexture.Sample(textureSampler, input.uv);
    const float metallic = saturate(draw.metallic * metallicRoughness.b);
    const float roughness = clamp(draw.roughness * metallicRoughness.g, kMinRoughness, 1.0);
    const float alpha = roughness * roughness;

    const float3 diffuseColor = baseColor.rgb * (1.0 - metallic);
    const float3 f0 = lerp(kDielectricF0, baseColor.rgb, metallic);

    const float3 normal = normalize(input.worldNormal);
    const float3 towardsView = normalize(frame.cameraPosition - input.worldPosition);
    // A normal interpolated across a curved surface can face slightly away from a camera that
    // still sees the triangle; a small floor keeps the visibility term finite there.
    const float nDotV = max(dot(normal, towardsView), 1e-4);

    float3 direct = float3(0.0, 0.0, 0.0);
    const float nDotL = dot(normal, frame.towardsLight.xyz);
    if (nDotL > 0.0) {
        const float3 halfVector = normalize(towardsView + frame.towardsLight.xyz);
        const float nDotH = saturate(dot(normal, halfVector));
        const float vDotH = saturate(dot(towardsView, halfVector));
        const float3 fresnel = schlickFresnel(f0, vDotH);
        const float3 diffuse = (1.0 - fresnel) * diffuseBrdf(diffuseColor);
        const float3 specular =
            fresnel * ggxDistribution(nDotH, alpha) * smithVisibility(nDotL, nDotV, alpha);
        direct = (diffuse + specular) * frame.lightIlluminance.rgb * nDotL;
    }

    const float3 reflected = reflect(-towardsView, normal);
    const Texture2D<float4> occlusionTexture = ResourceDescriptorHeap[draw.occlusionTextureIndex];
    const float occlusion =
        lerp(1.0, occlusionTexture.Sample(textureSampler, input.uv).r, draw.occlusionStrength);
    const float3 ambient = (diffuseColor * hemisphereLuminance(normal) +
                            hemisphereLuminance(reflected) * environmentBrdf(f0, roughness, nDotV)) *
                           occlusion;

    const Texture2D<float4> emissiveTexture = ResourceDescriptorHeap[draw.emissiveTextureIndex];
    const float3 emitted = draw.emissive * emissiveTexture.Sample(textureSampler, input.uv).rgb;

    return float4((direct + ambient + emitted) * frame.exposure, 1.0);
}
