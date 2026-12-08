// Draws the selection outline over the tone mapped back buffer (docs/adr/0031-editing-scenes.md).
// It shares the tone map pass's vertex shader, whose one triangle covers the whole back buffer;
// each pixel reads the selection mask, the same size, around the same place. A pixel the mask
// covers is left as it is; one within the outline's width of a pixel the mask covers, measured
// between pixel centres, becomes the outline colour; every other is left as it is.

// The root constants, set once for the pass in the root parameter the mesh pipeline uses for its
// draw constants. Must match OutlineConstants in renderer.cpp byte for byte.
struct OutlineConstants {
    // Linear; the back buffer's view encodes it to sRGB.
    float3 color;
    // Where the selection mask's view is in the descriptor heap.
    uint maskIndex;
    // How far the outline reaches from the mask, in pixels.
    int width;
};

ConstantBuffer<OutlineConstants> constants : register(b0);

float4 pixelMain(float4 position : SV_Position) : SV_Target {
    const Texture2D<float> mask = ResourceDescriptorHeap[constants.maskIndex];
    const int2 pixel = int2(position.xy);
    if (mask.Load(int3(pixel, 0)) > 0.5) {
        discard;
    }
    // A load outside the mask reads 0, so pixels at the window's edges need no care.
    const int width = constants.width;
    for (int dy = -width; dy <= width; ++dy) {
        for (int dx = -width; dx <= width; ++dx) {
            if ((dx * dx) + (dy * dy) <= width * width &&
                mask.Load(int3(pixel + int2(dx, dy), 0)) > 0.5) {
                return float4(constants.color, 1.0);
            }
        }
    }
    discard;
    return float4(0.0, 0.0, 0.0, 0.0);
}
