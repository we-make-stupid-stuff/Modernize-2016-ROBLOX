// Vera CLAIM #106 scene instance fragment fixture: R2 two-lamp shading (same formula as scene_ps); studs only when instance params[0]==1 (Workspace opt-in). CLAIM #111 fog LAST per old default.hlsl:314/:323.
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
Texture2D StudTex : register(t0);
SamplerState StudSampler : register(s1); // DXC separate descriptors: t0=image binding0, s1=sampler binding1 (Vulkan layout mirrors)
// CLAIM #113 shadow set1 (same contract as scene_ps.hlsl): dynamic UBO binding2 (lightVP@0+params@64, 80B)
// + D32 depth image binding0 + sampler binding1; explicit vk bindings pin set1, stud pair stays set0.
struct ShadowUBO {
    float4x4 lightVP;
    float4 params; // x=enabled(1/0) y=mapSize(1024) z=texelWorldSize w=0
};
[[vk::binding(2, 1)]]
cbuffer ShadowCB : register(b2) { ShadowUBO shadowUBO; } // 80B: lightVP@0 params@64
Texture2D ShadowMapTex [[vk::binding(0, 1)]] : register(t1);
SamplerState ShadowSampler [[vk::binding(1, 1)]] : register(s2);

struct VSOutput {
    float4 Position : SV_POSITION;
    [[vk::location(0)]] float4 Color : COLOR0;
    [[vk::location(1)]] float3 Normal : NORMAL0;
    [[vk::location(2)]] float3 WorldPos : TEXCOORD0;
    [[vk::location(3)]] float4 Params : TEXCOORD4;
    [[vk::location(4)]] float3 ViewDir : TEXCOORD1;
    [[vk::location(5)]] float FogFactor : TEXCOORD2;
};

float4 main(VSOutput input) : SV_TARGET {
    const float3 n = normalize(input.Normal);
    const float3 sunDir = normalize(instPush.sunDir.xyz); // direction TO the sun (old -Lamp0Dir), CPU computeSun
    const float ndotl = dot(n, sunDir);
    // CLAIM #113 shadow visibility (old common.h:240-252 single tap, NO PCF; blur pass is later):
    // visibility = 1 - step(d,z)*saturate(9-20|z-0.5|) (old *(g*w) collapses to enabled here).
    // Lamp0 diffuse term ONLY (task v1): ambient + Lamp1 unshadowed, specular untouched (old :297
    // multiplied specular too - v1 divergence, agents/vera.md). Outside [0,1] uv/z = lit (v1 guard).
    float shadowVis = 1.0f;
    if (shadowUBO.params.x > 0.5f) {
        // Receiver slope bias (v1 D32 necessity; old common.h:243 had no explicit bias - RGBA8 quantisation
        // masked the d==z equality that step() turns into shadow): offset along the normal by
        // texelWorld(params.z) * clamp(sqrt(1-ndotl^2)/ndotl, 0, 2).
        const float slopeBias = clamp(sqrt(max(0.0f, 1.0f - ndotl * ndotl)) / max(ndotl, 0.05f), 0.0f, 2.0f);
        const float3 biasedPos = input.WorldPos + n * (shadowUBO.params.z * slopeBias);
        const float4 lclip = mul(shadowUBO.lightVP, float4(biasedPos, 1.0f));
        const float3 lpos = lclip.xyz / lclip.w; // ortho w=1
        const float2 suv = lpos.xy * 0.5f + 0.5f; // Vulkan NDC->uv, self-consistent with the depth rasterizer (see scene_ps.hlsl)
        if (all(suv >= 0.0f) && all(suv <= 1.0f) && lpos.z >= 0.0f && lpos.z <= 1.0f) {
            const float d = ShadowMapTex.Sample(ShadowSampler, suv).r; // bilinear tap (old s3 Linear/Clamp)
            const float smShadow = step(d, lpos.z) * saturate(9.0f - 20.0f * abs(lpos.z - 0.5f)); // old common.h:243 verbatim
            shadowVis = 1.0f - smShadow;
        }
    }
    const float3 diffuseIntensity = instPush.ambientColor.rgb + instPush.lamp0.rgb * saturate(ndotl) * shadowVis + instPush.lamp1.rgb * max(-ndotl, 0.0f); // old HQ: AmbientColor + Lamp0*shadow + Lamp1 (:233, :293 shape, Lamp0-only shadow per task)
    const float specPower = instPush.texParams.y > 0.0f ? instPush.texParams.y : 64.0f; // v1 global (task); zero only from a stale push
    const float specStrength = instPush.texParams.z > 0.0f ? instPush.texParams.z : 0.35f; // v1 global (task); plastic per-material 0.4/gloss 9 is R5
    const float3 v = normalize(input.ViewDir);
    const float3 r = reflect(-sunDir, n);
    const float3 specular = pow(saturate(dot(r, v)), specPower) * saturate(ndotl) * specStrength; // task HQ form with old step(0,ndotl) gate as saturate (:234)
    float stud = 1.0f;
    if (input.Params.x > 0.5f && n.y > 0.9f) { // +Y top faces only, opt-in per instance
        if (instPush.texParams.x > 0.5f) {
            stud = StudTex.Sample(StudSampler, input.WorldPos.xz * 0.5f).r * 2.0f; // old default.hlsl:261 studs.r*2
        } else {
            const float2 f = frac(input.WorldPos.xz) - 0.5f;
            stud = 1.0f - 0.18f * smoothstep(0.18f, 0.32f, length(f)); // procedural fallback
        }
    }
    const float3 albedo = input.Color.rgb * stud;
    float3 color = saturate(albedo * diffuseIntensity + specular); // old combine minus light-grid/shadow terms (none exist yet)
    const float fogAlpha = saturate(input.FogFactor); // old default.hlsl:314
    color = lerp(instPush.fogColor.rgb, color, fogAlpha); // old default.hlsl:323 fog LAST, after diffuse+specular
    return float4(color, input.Color.a);
}
