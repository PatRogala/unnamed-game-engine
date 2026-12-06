// Draws the triangles of a frame (docs/adr/0013-drawing-the-first-triangle.md). There is no input
// layout: the vertex shader reads its vertex from a structured buffer it finds in the descriptor
// heap, at the index the renderer passes as a root constant.

// Must match real::render::Vertex byte for byte; a structured buffer packs it tightly, 28 bytes.
struct Vertex {
    float3 position; // clip space, w = 1
    float4 color;    // linear
};

// The root constants, set once per draw.
struct DrawConstants {
    uint vertexBufferIndex;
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
    const Vertex vertex = vertices[vertexId];

    Interpolated output;
    output.position = float4(vertex.position, 1.0);
    output.color = vertex.color;
    return output;
}

// The render target's view encodes this linear colour to sRGB.
float4 pixelMain(Interpolated input) : SV_Target {
    return input.color;
}
