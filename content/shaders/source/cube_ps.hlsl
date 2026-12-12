// Vera wave-3 cube fragment shader fixture: flat colour, no lighting yet.
struct VSOutput {
    float4 Position : SV_POSITION;
    float3 Color : COLOR0;
};

float4 main(VSOutput input) : SV_TARGET {
    return float4(input.Color, 1.0f);
}
