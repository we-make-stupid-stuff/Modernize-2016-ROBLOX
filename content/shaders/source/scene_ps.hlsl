// Vera CLAIM #106 scene fragment fixture: R2 two-lamp shading (old default.hlsl:233 HQ diffuse + :297 HQ specular shape, task constants); +Y studs per CLAIM #96. CLAIM #111 fog applied LAST per old default.hlsl:314/:323.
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
[[vk::push_constant]] ScenePush scenePush; // push layout 256B: model@0 viewProj@64 color@128 texParams@144 lamp0@160 lamp1@176 sunDir@192 camPos@208 ambientColor@224 fogColor@240 (CLAIM #111 append; FogParams ride sunDir.w/camPos.w in VS - PS needs only the FogFactor varying)
Texture2D StudTex : register(t0);
SamplerState StudSampler : register(s1); // DXC separate descriptors: t0=image binding0, s1=sampler binding1 (Vulkan layout mirrors)
// CLAIM #113 shadow set1: scene push is already 256B FULL (device maxPushConstantsSize=256), so lightVP
// rides a dynamic-offset UBO (binding2) next to the D32 depth image (binding0) + sampler (binding1).
// Explicit vk bindings pin set1 - the stud pair above stays set0 by DXC default allocation.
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
    [[vk::location(1)]] float FogFactor : TEXCOORD2;
    [[vk::location(2)]] float3 Normal : NORMAL0;
    [[vk::location(3)]] float3 WorldPos : TEXCOORD0;
    [[vk::location(4)]] float3 ViewDir : TEXCOORD1;
};

float4 main(VSOutput input) : SV_TARGET {
    const float3 n = normalize(input.Normal);
    const float3 sunDir = normalize(scenePush.sunDir.xyz); // direction TO the sun (old -Lamp0Dir), CPU computeSun
    const float ndotl = dot(n, sunDir);
    // CLAIM #113 shadow visibility (old common.h:240-252 single tap, NO PCF; blur pass is later):
    // smShadow = step(d,z)*saturate(9-20|z-0.5|) with d=stored depth, z=fragment light depth;
    // visibility = 1 - smShadow (old *(g * OutlineBrightness_ShadowInfo.w) collapses to enabled here).
    // Applied to the Lamp0 diffuse term ONLY (task v1): ambient + Lamp1 stay unshadowed; specular likewise
    // untouched (old default.hlsl:297 did multiply specular - v1 divergence, see agents/vera.md).
    // Outside the light ortho box ([0,1] uv/z) the fragment is lit (v1 guard; old clamp+fade approximated this).
    float shadowVis = 1.0f;
    if (shadowUBO.params.x > 0.5f) {
        // Receiver slope bias (v1 D32 necessity, documented divergence from old common.h:243 which had
        // no explicit bias): with a float depth map a planar receiver samples d==z exactly and step(d,z)=1
        // self-shadows everywhere; the old RGBA8 store quantised that equality away. Offset the receiver
        // along its normal by texelWorld * clamp(sqrt(1-ndotl^2)/ndotl, 0, 2) (params.z = texel world size).
        const float slopeBias = clamp(sqrt(max(0.0f, 1.0f - ndotl * ndotl)) / max(ndotl, 0.05f), 0.0f, 2.0f);
        const float3 biasedPos = input.WorldPos + n * (shadowUBO.params.z * slopeBias);
        const float4 lclip = mul(shadowUBO.lightVP, float4(biasedPos, 1.0f));
        const float3 lpos = lclip.xyz / lclip.w; // ortho w=1
        const float2 suv = lpos.xy * 0.5f + 0.5f; // Vulkan NDC->uv (framebuffer y-down == texture v-down, self-consistent with the depth rasterizer)
        if (all(suv >= 0.0f) && all(suv <= 1.0f) && lpos.z >= 0.0f && lpos.z <= 1.0f) {
            const float d = ShadowMapTex.Sample(ShadowSampler, suv).r; // bilinear tap (old s3 Linear/Clamp single tap)
            const float smShadow = step(d, lpos.z) * saturate(9.0f - 20.0f * abs(lpos.z - 0.5f)); // old common.h:243 verbatim
            shadowVis = 1.0f - smShadow;
        }
    }
    const float3 diffuseIntensity = scenePush.ambientColor.rgb + scenePush.lamp0.rgb * saturate(ndotl) * shadowVis + scenePush.lamp1.rgb * max(-ndotl, 0.0f); // old HQ: AmbientColor + saturate(ndotl)*Lamp0*shadow + max(-ndotl,0)*Lamp1 (:233, :293 shape, Lamp0-only shadow per task)
    const float specPower = scenePush.texParams.y > 0.0f ? scenePush.texParams.y : 64.0f; // v1 global (task); zero only from a stale push
    const float specStrength = scenePush.texParams.z > 0.0f ? scenePush.texParams.z : 0.35f; // v1 global (task); plastic per-material 0.4/gloss 9 is R5
    const float3 v = normalize(input.ViewDir);
    const float3 r = reflect(-sunDir, n);
    const float3 specular = pow(saturate(dot(r, v)), specPower) * saturate(ndotl) * specStrength; // task HQ form: white specColor; saturate(ndotl) is the old step(0,ndotl) gate (:234)
    float stud = 1.0f;
    if (n.y > 0.9f) { // +Y top faces only (plate tops, block tops)
        if (scenePush.texParams.x > 0.5f) {
            stud = StudTex.Sample(StudSampler, input.WorldPos.xz * 0.5f).r * 2.0f; // Studs.png tile is 2x2 studs: one repeat per 2 world units; old default.hlsl:261 albedo *= studs.r*2
        } else {
            const float2 f = frac(input.WorldPos.xz) - 0.5f;
            stud = 1.0f - 0.18f * smoothstep(0.18f, 0.32f, length(f)); // procedural fallback: stud centre 1.0, rim/between 0.82
        }
    }
    const float3 albedo = input.Color.rgb * stud;
    float3 color = saturate(albedo * diffuseIntensity + specular); // old combine minus light-grid/shadow terms (none exist yet)
    const float fogAlpha = saturate(input.FogFactor); // old default.hlsl:314
    color = lerp(scenePush.fogColor.rgb, color, fogAlpha); // old default.hlsl:323 fog LAST, after diffuse+specular (studs are albedo, applied before combine)
    return float4(color, input.Color.a);
}
