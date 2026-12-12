// Vera CLAIM #113 legacy shadow depth VS fixture: per-part model+lightVP push (128B), position only.
// Old write contract: shadow.hlsl ShadowVS transforms posWorld by the light view-projection and the
// PS stores lpos.z (common.h:235-238); v1 stores hardware depth (D32) instead of float4(z,1,0,0).
struct ShadowLegacyPush {
    float4x4 model;
    float4x4 lightVP;
};
[[vk::push_constant]] ShadowLegacyPush shadowPush;

struct VSInput {
    [[vk::location(0)]] float3 Position : POSITION;
};

float4 main(VSInput input) : SV_POSITION {
    const float3 worldPos = mul(shadowPush.model, float4(input.Position, 1.0f)).xyz;
    return mul(shadowPush.lightVP, float4(worldPos, 1.0f));
}
