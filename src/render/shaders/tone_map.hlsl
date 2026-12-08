// Turns the exposed scene in the high dynamic range target into the back buffer's colours, with
// the frame's tone mapper (docs/adr/0026-physically-based-shading-in-physical-light-units.md and
// "tone mapping" in CONTEXT.md). One triangle covers the whole back buffer; each pixel reads the
// texel at the same place, since the target and the back buffer are the same size. The texel's
// alpha is how much of it the drawables and the environment covered: 1 where an opaque surface or
// the environment did, 0, as the target was cleared, where nothing did, and between where only
// transparent surfaces did. Its colour is then the transparent surfaces' light already multiplied
// by that coverage, which is divided out again before tone mapping, so that the surfaces are tone
// mapped as they are, and the result is blended over the frame's clear colour by the coverage. The
// clear colour is not tone mapped. The back buffer's view encodes the linear result to sRGB
// (docs/adr/0030-cut-out-and-transparent-materials.md).

// The root constants, set once for the pass in the root parameter the mesh pipeline uses for its
// draw constants. Must match ToneMapConstants in renderer.cpp byte for byte.
struct ToneMapConstants {
    // Linear: the back buffer's colour where nothing was drawn.
    float4 clearColor;
    // Where the high dynamic range target's view is in the descriptor heap.
    uint hdrTargetIndex;
    // One of the kToneMapper values below.
    uint toneMapper;
};

// Must match real::render::ToneMapper.
static const uint kToneMapperPbrNeutral = 0;
static const uint kToneMapperAgX = 1;
static const uint kToneMapperNone = 2;

ConstantBuffer<ToneMapConstants> constants : register(b0);

// A triangle twice the back buffer's width and height, whose corners are at NDC (-1, -1), (3, -1)
// and (-1, 3), so that the part inside the back buffer covers all of it without a diagonal seam.
float4 vertexMain(uint vertexId : SV_VertexID) : SV_Position {
    const float2 corner = float2((vertexId << 1) & 2, vertexId & 2);
    return float4((corner * 2.0) - 1.0, 0.0, 1.0);
}

// Khronos PBR Neutral, as the Khronos reference implementation has it:
// https://github.com/KhronosGroup/ToneMapping/blob/main/PBR_Neutral/README.md
// Colours below the compression threshold keep their hue and saturation. The offset takes away the
// 4% that a dielectric's specular reflection adds to a lit surface, so that a surface of base
// colour c lit by a white light of 1 shows c; it fades out towards black.
float3 pbrNeutral(float3 color) {
    const float startCompression = 0.8 - 0.04;
    const float desaturation = 0.15;

    const float x = min(color.r, min(color.g, color.b));
    const float offset = x < 0.08 ? x - (6.25 * x * x) : 0.04;
    color -= offset;

    const float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression) {
        return color;
    }

    const float d = 1.0 - startCompression;
    const float newPeak = 1.0 - (d * d / (peak + d - startCompression));
    color *= newPeak / peak;

    const float g = 1.0 - (1.0 / ((desaturation * (peak - newPeak)) + 1.0));
    return lerp(color, newPeak.xxx, g);
}

// AgX, as Benjamin Wrensch's minimal fit of Troy Sobotka's AgX has it, with its default look:
// https://iolite-engine.com/blog_posts/minimal_agx_implementation
// A sixth-order polynomial stands in for AgX's sigmoid over a log2 encoding from -12.47393 to
// 4.026069 EV around middle grey. Its matrices are written here as in the original GLSL, whose
// mat3 constructor takes columns, so they multiply a row vector from the right.
float3 agxContrast(float3 x) {
    const float3 x2 = x * x;
    const float3 x4 = x2 * x2;
    return (15.5 * x4 * x2) - (40.14 * x4 * x) + (31.96 * x4) - (6.868 * x2 * x) + (0.4298 * x2) +
           (0.1191 * x) - 0.00232;
}

float3 agx(float3 color) {
    const float3x3 inset = float3x3(0.842479062253094, 0.0423282422610123, 0.0423756549057051,
                                    0.0784335999999992, 0.878468636469772, 0.0784336,
                                    0.0792237451477643, 0.0791661274605434, 0.879142973793104);
    const float3x3 outset = float3x3(1.19687900512017, -0.0528968517574562, -0.0529716355144438,
                                     -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
                                     -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
    const float minEv = -12.47393;
    const float maxEv = 4.026069;

    // The log of zero is minus infinity, which the clamp takes to minEv; a negative input would
    // give NaN, so it is taken as zero first.
    float3 encoded = mul(max(color, 0.0), inset);
    encoded = clamp(log2(encoded), minEv, maxEv);
    encoded = (encoded - minEv) / (maxEv - minEv);
    encoded = agxContrast(encoded);

    // The curve's output is display-encoded with a 2.2 power; decoded back to linear here, since
    // the back buffer's view encodes to sRGB itself.
    const float3 display = max(mul(encoded, outset), 0.0);
    return pow(display, 2.2);
}

float4 pixelMain(float4 position : SV_Position) : SV_Target {
    const Texture2D<float4> hdrTarget = ResourceDescriptorHeap[constants.hdrTargetIndex];
    const float4 exposed = hdrTarget.Load(int3(position.xy, 0));
    const float coverage = saturate(exposed.a);
    if (coverage <= 0.0) {
        return constants.clearColor;
    }
    const float3 unblended = exposed.rgb / coverage;

    float3 mapped;
    switch (constants.toneMapper) {
    case kToneMapperPbrNeutral:
        mapped = pbrNeutral(unblended);
        break;
    case kToneMapperAgX:
        mapped = agx(unblended);
        break;
    default:
        // kToneMapperNone: the back buffer's view clips at 1.
        mapped = unblended;
        break;
    }
    return lerp(constants.clearColor, float4(mapped, 1.0), coverage);
}
