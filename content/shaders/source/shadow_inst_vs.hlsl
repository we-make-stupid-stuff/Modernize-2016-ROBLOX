// Vera CLAIM #113 instanced shadow depth VS fixture: per-instance model columns (binding1, 96B
// SceneInstance layout, same buffers the main instanced pass draws) + lightVP push (64B, vertex stage).
struct ShadowInstPush { float4x4 lightVP; };
[[vk::push_constant]] ShadowInstPush shadowPush; // push offset 0, 64B

struct VSInput {
    [[vk::location(0)]] float3 Position : POSITION;
    [[vk::location(2)]] float4 ModelCol0 : TEXCOORD0;
    [[vk::location(3)]] float4 ModelCol1 : TEXCOORD1;
    [[vk::location(4)]] float4 ModelCol2 : TEXCOORD2;
    [[vk::location(5)]] float4 ModelCol3 : TEXCOORD3;
};

float4 main(VSInput input) : SV_POSITION {
    const float3 worldPos = input.ModelCol0.xyz * input.Position.x + input.ModelCol1.xyz * input.Position.y + input.ModelCol2.xyz * input.Position.z + input.ModelCol3.xyz;
    return mul(shadowPush.lightVP, float4(worldPos, 1.0f));
}
