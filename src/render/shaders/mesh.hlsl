// Draws a frame's drawables: each one's mesh through the camera
// (docs/adr/0014-camera-and-transforms-on-the-gpu.md), in its material's base colour times its
// base colour texture (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md), lit by the
// frame's directional light and ambient light in physical units and exposed by the camera
// (docs/adr/0026-physically-based-shading-in-physical-light-units.md). There is no input layout:
// the vertex shader reads its vertex from the mesh's structured buffer, which it finds in the
// descriptor heap at the index the renderer passes as a root constant, and the pixel shader finds
// its texture the same way.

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
    // The inverse transpose of the upper 3x3 of the drawable's transform, in the upper 3x3: it
    // keeps normals perpendicular to their surfaces under non-uniform scale. The rest is unused.
    column_major float4x4 worldNormalFromLocal;
    // The material's base colour, linear.
    float4 baseColor;
    // Where the mesh's vertex buffer view is in the descriptor heap.
    uint vertexBufferIndex;
    // Where the material's base colour texture's view is in the descriptor heap. A material
    // without a texture gets a 1x1 white one, so there is always one to sample.
    uint baseColorTextureIndex;
};

// The root constants, set once per frame. Must match FrameConstants in renderer.cpp byte for byte.
// Each colour or direction fills a 16-byte row whose w is unused, and the exposure follows them.
struct FrameConstants {
    // World space, one unit long: the opposite of the way the light travels.
    float4 towardsLight;
    // Linear, in lux: the light's tint times its illuminance.
    float4 lightIlluminance;
    // Linear, in nits: the ambient light a surface facing straight up sees, and one facing
    // straight down.
    float4 skyLuminance;
    float4 groundLuminance;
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
    // World space; no longer one unit long once interpolated across a triangle.
    float3 worldNormal : NORMAL;
    float2 uv : TEXCOORD;
};

// The draw is indexed and starts at vertex 0, so SV_VertexID is the index value itself.
Interpolated vertexMain(uint vertexId : SV_VertexID) {
    const StructuredBuffer<Vertex> vertices = ResourceDescriptorHeap[draw.vertexBufferIndex];
    const Vertex vertex = vertices[vertexId];

    Interpolated output;
    output.position = mul(draw.clipFromLocal, float4(vertex.position, 1.0));
    output.worldNormal = mul((float3x3)draw.worldNormalFromLocal, vertex.normal);
    output.uv = vertex.uv;
    return output;
}

static const float kPi = 3.14159265358979;

// The diffuse part of the surface's BRDF: Lambert, the light it scatters equally in every
// direction. Its own function, so that another diffuse model can be compared against it later.
float3 diffuseBrdf(float3 baseColor) {
    return baseColor / kPi;
}

// Lambert diffuse lit by the directional light, in lux, and the hemisphere ambient light, in nits;
// no specular. Light arriving with the same luminance L from the whole hemisphere above a surface
// gives it an illuminance of π × L, which the BRDF's 1/π cancels, so the ambient term is
// baseColor × L. Tilted θ from straight up, a surface gets (1 + cos θ) / 2 of that from the sky
// and the rest from the ground, so blending the two by N.y × 0.5 + 0.5 is exact for a sky and a
// ground that are each uniform. The result is exposed
// before it is written (pre-exposure), so the high dynamic range target holds small values that
// fit its 16-bit floats; the tone map pass then turns them into the back buffer's colours. Every
// surface is drawn opaque, so alpha is written as 1: the target is cleared to an alpha of 0, and
// the tone map pass shows the clear colour where nothing was drawn. The texture's sRGB view
// decodes its texels to linear before they are filtered.
float4 pixelMain(Interpolated input) : SV_Target {
    const Texture2D<float4> baseColorTexture = ResourceDescriptorHeap[draw.baseColorTextureIndex];
    const float4 baseColor = draw.baseColor * baseColorTexture.Sample(textureSampler, input.uv);

    const float3 normal = normalize(input.worldNormal);
    const float facing = max(0.0, dot(normal, frame.towardsLight.xyz));
    const float3 direct = diffuseBrdf(baseColor.rgb) * frame.lightIlluminance.rgb * facing;
    const float skyFraction = normal.y * 0.5 + 0.5;
    const float3 ambientLuminance =
        lerp(frame.groundLuminance.rgb, frame.skyLuminance.rgb, skyFraction);
    const float3 ambient = baseColor.rgb * ambientLuminance;
    return float4((direct + ambient) * frame.exposure, 1.0);
}
