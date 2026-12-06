// Draws a frame's drawables: each one's mesh through the camera
// (docs/adr/0014-camera-and-transforms-on-the-gpu.md), in its material's base colour times its
// base colour texture (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md) lit by the frame's directional light
// (docs/adr/0025-one-directional-light-with-lambert-shading.md). There is no input layout: the
// vertex shader reads its vertex from the mesh's structured buffer, which it finds in the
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
// Each colour or direction fills a 16-byte row; w is unused.
struct FrameConstants {
    // World space, one unit long: the opposite of the way the light travels.
    float4 towardsLight;
    // Linear, strength included.
    float4 lightColor;
    // Linear.
    float4 ambientColor;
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

// Lambert diffuse with a constant ambient colour, no specular. The texture's sRGB view decodes its
// texels to linear before they are filtered. The render target's view encodes this linear colour
// to sRGB, clipping it at 1.
float4 pixelMain(Interpolated input) : SV_Target {
    const Texture2D<float4> baseColorTexture = ResourceDescriptorHeap[draw.baseColorTextureIndex];
    const float4 baseColor = draw.baseColor * baseColorTexture.Sample(textureSampler, input.uv);

    const float3 normal = normalize(input.worldNormal);
    const float facing = max(0.0, dot(normal, frame.towardsLight.xyz));
    const float3 light = frame.ambientColor.rgb + (frame.lightColor.rgb * facing);
    return float4(baseColor.rgb * light, baseColor.a);
}
