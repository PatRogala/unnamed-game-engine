// Draws the triangles of a frame (docs/adr/0013-drawing-the-first-triangle.md) through the camera
// (docs/adr/0014-camera-and-transforms-on-the-gpu.md). There is no input layout: the vertex shader
// reads its vertex from a structured buffer it finds in the descriptor heap, at the index the
// renderer passes as a root constant.

// Must match real::render::Vertex byte for byte; a structured buffer packs it tightly, 28 bytes.
struct Vertex {
    float3 position; // the drawable's local space
    float4 color;    // linear
};

// The root constants, set once per draw. Must match DrawConstants in renderer.cpp byte for byte.
struct DrawConstants {
    // Column-major is DXC's default, written out because the renderer relies on it: each column
    // takes one 16-byte row, which is how glm::mat4 is laid out, so the matrix is copied without
    // transposing it (docs/math-conventions.md).
    column_major float4x4 clipFromLocal;
    uint vertexBufferIndex;
    // Where the drawable's vertices start in the frame's vertex buffer. Each draw starts at vertex
    // 0, so SV_VertexID counts from 0 whatever the API does with a draw's start location.
    uint firstVertex;
};

ConstantBuffer<DrawConstants> draw : register(b0);

// What the vertex shader hands the rasterizer, which interpolates it across the triangle for the
// pixel shader.
struct Interpolated {
    float4 position : SV_Position;
    float4 color : COLOR;
};

Interpolated vertexMain(uint vertexId : SV_VertexID) {
    const StructuredBuffer<Vertex> vertices = ResourceDescriptorHeap[draw.vertexBufferIndex];
    const Vertex vertex = vertices[draw.firstVertex + vertexId];

    Interpolated output;
    output.position = mul(draw.clipFromLocal, float4(vertex.position, 1.0));
    output.color = vertex.color;
    return output;
}

// The render target's view encodes this linear colour to sRGB.
float4 pixelMain(Interpolated input) : SV_Target {
    return input.color;
}
