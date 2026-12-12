// Vera CLAIM #106 scene vertex fixture: wave-5 push transform + world normal/pos + ViewDir varying (camPos-worldPos per old default.hlsl:98); PS does the R2 two-lamp lighting. CLAIM #111 fog factor varying per old default.hlsl:96.
struct ScenePush {
    float4x4 model;
    float4x4 viewProj;
    float4 color;
    float4 texParams;
    float4 lamp0;
    float4 lamp1;
    float4 sunDir;
    float4 camPos;
    float4 ambientColor;
    float4 fogColor;
};
[[vk::push_constant]] ScenePush scenePush; // push layout 256B: model@0 viewProj@64 color@128 texParams@144 lamp0@160 lamp1@176 sunDir@192 camPos@208 ambientColor@224 fogColor@240 (CLAIM #111 append; device 256B cap - FogParams.z/w ride sunDir.w/camPos.w, see main)

struct VSInput {
    [[vk::location(0)]] float3 Position : POSITION;
    [[vk::location(2)]] float3 Normal : NORMAL;
};

struct VSOutput {
    float4 Position : SV_POSITION;
    [[vk::location(0)]] float4 Color : COLOR0;
    [[vk::location(1)]] float FogFactor : TEXCOORD2;
    [[vk::location(2)]] float3 Normal : NORMAL0;
    [[vk::location(3)]] float3 WorldPos : TEXCOORD0;
    [[vk::location(4)]] float3 ViewDir : TEXCOORD1;
};

VSOutput main(VSInput input) {
    VSOutput output;
    output.WorldPos = mul(scenePush.model, float4(input.Position, 1.0f)).xyz;
    output.Position = mul(scenePush.viewProj, float4(output.WorldPos, 1.0f));
    output.Color = scenePush.color;
    output.Normal = mul((float3x3)scenePush.model, input.Normal); // upper-3x3 of model: rotation (+scale) applied, translation dropped; non-uniform scale skews normals, acceptable v1 (PS renormalizes)
    output.ViewDir = scenePush.camPos.xyz - output.WorldPos; // old default.hlsl:98 View_Depth.xyz, PS normalizes per pixel
    output.FogFactor = (scenePush.sunDir.w - output.Position.w) * scenePush.camPos.w; // old default.hlsl:96 (FogParams.z-HPosition.w)*FogParams.w verbatim on mapped slots: sunDir.w=FogParams.z (end), camPos.w=FogParams.w (1/(end-begin)); PS saturates (:314)
    return output;
}
