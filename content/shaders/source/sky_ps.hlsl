// Vera wave-9 sky fragment fixture + CLAIM #102 cubemap: exact per-pixel ray from NDC+basis varyings, textureCube(dir) when TexFlag=1 else the wave-9 gradient; sun glow on both paths (no sun disc mesh).
TextureCube SkyTex : register(t0); // CLAIM #102 plainsky512 cube (VulkanSky layer order rt,lf,up,dn,bk,ft)
SamplerState SkySampler : register(s1); // DXC separate descriptors: t0=image binding0, s1=sampler binding1 (studs precedent)
struct VSOutput {
    float4 Position : SV_POSITION;
    [[vk::location(0)]] float3 P : TEXCOORD0;
    [[vk::location(1)]] float3 SunDir : TEXCOORD1;
    [[vk::location(2)]] float4 HorizonColor : TEXCOORD2;
    [[vk::location(3)]] float4 ZenithColor : TEXCOORD3;
    [[vk::location(4)]] float TexFlag : TEXCOORD4;
    [[vk::location(5)]] float3 BasisR : TEXCOORD5;
    [[vk::location(6)]] float3 BasisU : TEXCOORD6;
    [[vk::location(7)]] float3 BasisF : TEXCOORD7;
};

float4 main(VSOutput input) : SV_TARGET {
    const float3 dir = normalize(input.BasisF + input.P.x * input.BasisR - input.P.y * input.BasisU); // minus on up (persp m[5]=-f flips NDC y); exact per pixel, unlike lerped pre-normalized vertex dirs
    float3 color;
    if (input.TexFlag > 0.5f) {
        color = SkyTex.Sample(SkySampler, dir).rgb; // CLAIM #102: world dir straight into the cube sampler
    } else {
        const float h = pow(saturate(dir.y), 0.55f); // below-horizon clamps to horizon colour; plate covers most of it
        color = lerp(input.HorizonColor.rgb, input.ZenithColor.rgb, h); // wave-9 gradient fallback (faces missing)
    }
    const float sunDot = dot(dir, normalize(input.SunDir));
    color += float3(0.30f, 0.28f, 0.22f) * pow(saturate(sunDot), 18.0f); // kept on both paths per task (see vera.md sun-in-faces report)
    color += float3(0.32f, 0.31f, 0.27f) * smoothstep(0.93f, 0.995f, sunDot); // pale glow core toward the sun, not a disc mesh
    return float4(saturate(color), 1.0f);
}
