// Draws the frame's environment behind the scene
// (docs/adr/0029-image-based-lighting-from-an-hdr-environment.md): one triangle over the whole high
// dynamic range target at depth 0, which with reversed-Z is infinitely far away, so that the
// pipeline's depth test lets it through only where no drawable has written a nearer depth. Each
// pixel samples the environment's source cubemap in the direction the camera sees through it and
// writes that luminance exposed, with an alpha of 1, so that the tone map pass maps it like a
// drawable's light rather than putting the clear colour there.

// The root constants, set once for the pass in the root parameter the mesh pipeline uses for its
// draw constants. Must match BackgroundConstants in renderer.cpp byte for byte.
struct BackgroundConstants {
    // Maps a point in clip space to a direction to sample the environment in: from clip space to
    // view space, turned into world space without moving, then turned back by the environment's
    // yaw. Column-major, as glm::mat4 is laid out (docs/math-conventions.md).
    column_major float4x4 environmentFromClip;
    // The camera's exposureMultiplier().
    float exposure;
    // Where the view of the environment's source cubemap is in the descriptor heap.
    uint environmentIndex;
};

ConstantBuffer<BackgroundConstants> constants : register(b0);

// The lookup tables' sampler, bilinear within the level asked for, which here is always the most
// detailed; a cubemap is filtered across its faces' edges whatever the address mode.
SamplerState mostDetailedLevel : register(s2);

struct Interpolated {
    float4 position : SV_Position;
    // The pixel's x and y in NDC.
    float2 ndc : NDC;
};

// A triangle twice the target's width and height, as the tone map pass draws, at depth 0.
Interpolated vertexMain(uint vertexId : SV_VertexID) {
    const float2 corner = float2((vertexId << 1) & 2, vertexId & 2);
    const float2 ndc = (corner * 2.0) - 1.0;
    Interpolated result;
    result.position = float4(ndc, 0.0, 1.0);
    result.ndc = ndc;
    return result;
}

float4 pixelMain(Interpolated input) : SV_Target {
    // The pixel's point on the near plane, at depth 1, lies along the direction the camera sees
    // through it. The near plane is in front of the camera, so w is positive.
    const float4 onNearPlane = mul(constants.environmentFromClip, float4(input.ndc, 1.0, 1.0));
    const float3 direction = onNearPlane.xyz / onNearPlane.w;
    const TextureCube<float4> environment = ResourceDescriptorHeap[constants.environmentIndex];
    const float3 luminance = environment.SampleLevel(mostDetailedLevel, direction, 0.0).rgb;
    return float4(luminance * constants.exposure, 1.0);
}
