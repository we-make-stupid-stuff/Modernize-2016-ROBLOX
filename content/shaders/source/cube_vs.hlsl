// Vera wave-3 cube vertex shader fixture: MVP transform, pass colour through.
cbuffer MatrixBuffer : register(b0) { float4x4 mvp; }

struct VSInput {
    float3 Position : POSITION;
    float3 Color : COLOR0;
};

struct VSOutput {
    float4 Position : SV_POSITION;
    float3 Color : COLOR0;
};

VSOutput main(VSInput input) {
    VSOutput output;
    output.Position = mul(mvp, float4(input.Position, 1.0f));
    output.Color = input.Color;
    return output;
}
