// Vera CLAIM #106 scene instance vertex fixture: per-instance model/color/params (binding 1, 96B) + ViewDir varying; push 192B (viewProj texParams lamp0 lamp1 sunDir camPos ambientColor fogColor fogParams CLAIM #111 append).
struct InstPush {
    float4x4 viewProj;
    float4 texParams;
    float4 lamp0;
    float4 lamp1;
    float4 sunDir;
    float4 camPos;
    float4 ambientColor;
    float4 fogColor;
    float4 fogParams;
};
[[vk::push_constant]] InstPush instPush; // push layout 192B: viewProj@0 texParams@64 lamp0@80 lamp1@96 sunDir@112 camPos@128 ambientColor@144 fogColor@160 fogParams@176 (CLAIM #111 append)

struct VSInput {
    [[vk::location(0)]] float3 Position : POSITION;
    [[vk::location(1)]] float3 Normal : NORMAL;
    [[vk::location(2)]] float4 ModelCol0 : TEXCOORD0;
    [[vk::location(3)]] float4 ModelCol1 : TEXCOORD1;
    [[vk::location(4)]] float4 ModelCol2 : TEXCOORD2;
    [[vk::location(5)]] float4 ModelCol3 : TEXCOORD3;
    [[vk::location(6)]] float4 Color : COLOR0;
    [[vk::location(7)]] float4 Params : TEXCOORD4;
};

struct VSOutput {
    float4 Position : SV_POSITION;
    [[vk::location(0)]] float4 Color : COLOR0;
    [[vk::location(1)]] float3 Normal : NORMAL0;
    [[vk::location(2)]] float3 WorldPos : TEXCOORD0;
    [[vk::location(3)]] float4 Params : TEXCOORD4;
    [[vk::location(4)]] float3 ViewDir : TEXCOORD1;
    [[vk::location(5)]] float FogFactor : TEXCOORD2;
};

VSOutput main(VSInput input) {
    VSOutput output;
    output.WorldPos = input.ModelCol0.xyz * input.Position.x + input.ModelCol1.xyz * input.Position.y + input.ModelCol2.xyz * input.Position.z + input.ModelCol3.xyz; // column-major model columns, same memory layout as ScenePush.model
    output.Position = mul(instPush.viewProj, float4(output.WorldPos, 1.0f));
    output.Normal = input.ModelCol0.xyz * input.Normal.x + input.ModelCol1.xyz * input.Normal.y + input.ModelCol2.xyz * input.Normal.z; // upper-3x3 columns; non-uniform scale skews normals, PS renormalizes (wave-8 caveat)
    output.Color = input.Color;
    output.Params = input.Params;
    output.ViewDir = instPush.camPos.xyz - output.WorldPos; // old default.hlsl:98, PS normalizes per pixel
    output.FogFactor = (instPush.fogParams.z - output.Position.w) * instPush.fogParams.w; // old default.hlsl:96 verbatim; PS saturates (:314)
    return output;
}
