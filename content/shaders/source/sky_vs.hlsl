// Vera wave-9 sky vertex fixture + CLAIM #102 texParams: fullscreen triangle; PS reconstructs the exact per-pixel ray from NDC + basis varyings (VS-normalized dirs lerp 18deg off at screen centre across this oversized triangle - measured, see vera.md).
struct SkyPush {
    float4 right;
    float4 up;
    float4 forward;
    float4 sunDir;
    float4 horizon;
    float4 zenith;
    float4 texParams; // CLAIM #102: x=1 cubemap sample, x=0 gradient fallback (112B push, wave-9 layout prefix unchanged)
};
[[vk::push_constant]] SkyPush skyPush; // push layout: 7x float4 = 112B, stage VERTEX

struct VSOutput {
    float4 Position : SV_POSITION;
    [[vk::location(0)]] float3 P : TEXCOORD0; // NDC xy of this pixel (linear interpolation is exact for this varying)
    [[vk::location(1)]] float3 SunDir : TEXCOORD1;
    [[vk::location(2)]] float4 HorizonColor : TEXCOORD2;
    [[vk::location(3)]] float4 ZenithColor : TEXCOORD3;
    [[vk::location(4)]] float TexFlag : TEXCOORD4; // CLAIM #102: PS cubemap-vs-gradient select
    [[vk::location(5)]] float3 BasisR : TEXCOORD5; // pre-scaled camera basis (constant per frame: interpolation exact)
    [[vk::location(6)]] float3 BasisU : TEXCOORD6;
    [[vk::location(7)]] float3 BasisF : TEXCOORD7;
};

VSOutput main(uint vertexID : SV_VertexID) {
    VSOutput output;
    const float2 p = float2(vertexID == 1 ? 3.0f : -1.0f, vertexID == 2 ? 3.0f : -1.0f); // fullscreen triangle in NDC, z=1 (drawn first, ALWAYS depth, no write)
    output.Position = float4(p, 1.0f, 1.0f);
    output.P = float3(p, 0.0f);
    output.SunDir = skyPush.sunDir.xyz;
    output.HorizonColor = skyPush.horizon;
    output.ZenithColor = skyPush.zenith;
    output.TexFlag = skyPush.texParams.x;
    output.BasisR = skyPush.right.xyz;
    output.BasisU = skyPush.up.xyz;
    output.BasisF = skyPush.forward.xyz;
    return output;
}
