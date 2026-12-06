// Draws a frame's drawables: each one's mesh through the camera
// (docs/adr/0014-camera-and-transforms-on-the-gpu.md), in its material's base colour
// (docs/adr/0022-meshes-materials-and-textures-on-the-gpu.md). There is no input layout: the
// vertex shader reads its vertex from the mesh's structured buffer, which it finds in the
// descriptor heap at the index the renderer passes as a root constant.

// Must match real::render::Vertex byte for byte; a structured buffer packs it tightly, 32 bytes.
struct Vertex {
    float3 position; // the mesh's local space
    float3 normal;   // the mesh's local space; not used until lighting
    float2 uv;       // not used until textures
};

// The root constants, set once per draw. Must match DrawConstants in renderer.cpp byte for byte.
struct DrawConstants {
    // Column-major is DXC's default, written out because the renderer relies on it: each column
    // takes one 16-byte row, which is how glm::mat4 is laid out, so the matrix is copied without
    // transposing it (docs/math-conventions.md).
    column_major float4x4 clipFromLocal;
    // The material's base colour, linear.
    float4 baseColor;
    // Where the mesh's vertex buffer view is in the descriptor heap.
    uint vertexBufferIndex;
};

ConstantBuffer<DrawConstants> draw : register(b0);

// What the vertex shader hands the rasterizer.
struct Interpolated {
    float4 position : SV_Position;
};

// The draw is indexed and starts at vertex 0, so SV_VertexID is the index value itself.
Interpolated vertexMain(uint vertexId : SV_VertexID) {
    const StructuredBuffer<Vertex> vertices = ResourceDescriptorHeap[draw.vertexBufferIndex];
    const Vertex vertex = vertices[vertexId];

    Interpolated output;
    output.position = mul(draw.clipFromLocal, float4(vertex.position, 1.0));
    return output;
}

// The render target's view encodes this linear colour to sRGB.
float4 pixelMain(Interpolated input) : SV_Target {
    return draw.baseColor;
}
