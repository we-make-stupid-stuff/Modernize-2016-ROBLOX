// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanLighting.h - old two-lamp Lighting model: TimeOfDay sun + packed key/fill lamps (research R2).
//
//	TODOS: per-material specular (R5), moon-as-lamp source selection (see agents/vera.md)
// ================================
#pragma once

namespace RobloxPlatform {
namespace Renderer {

// Lighting datamodel subset for the sun/lamp computation (old defaults: App/v8datamodel/Lighting.cpp:54-73 + LightingParameters.h:23).
struct LightingProps {
    float clockTime = 14.0f; // hours 0-24 (wraps), old TimeOfDay default 14:00:00
    float geographicLatitude = 41.7333f; // degrees, BROWN_UNIVERSITY_LATITUDE old default
    float brightness = 1.0f; // old Brightness default 1, clamped 0.05..5 in packing
    float colorShiftTop[3] = {0.0f, 0.0f, 0.0f}; // old ColorShift_Top default black
    float colorShiftBottom[3] = {0.0f, 0.0f, 0.0f}; // old ColorShift_Bottom default black
    bool physicallyCorrect = true; // old default: true sun position (false = legacy fake sun)
    float fogBegin = 0.0f; // old FogStart default 0 (Lighting.cpp fogStart(0.0f)); appended CLAIM #111, mirrors Core::LightingProps
    float fogEnd = 100000.0f; // old FogEnd default 100000 = fog off at scene scales (Lighting.cpp fogEnd(100000.0f))
    float fogColor[3] = {0.75f, 0.75f, 0.75f}; // old FogColor default (0.75,0.75,0.75) (Lighting.cpp fogColor(0.75f,0.75f,0.75f))
    bool globalShadows = false; // old GlobalShadows default FALSE (Lighting.cpp:67 globalShadows(false), spec R2.5); appended CLAIM #113, Renderer-side gate only (not forwarded to Core computeSunSolution - the sun/lamp math is shadow-independent)
};

// computeSun() result: sunDirWorld is the active-source direction TO the sun/moon (Lamp0Dir = -sunDirWorld in old globals); sunColor/fillColor are the packed Lamp0/Lamp1 colours.
struct SunSolution {
    float sunDirWorld[3] = {0.0f, 1.0f, 0.0f}; // Core active source (true sun, or moon when trueSun.y <= -0.3)
    float sunColor[3] = {0.0f, 0.0f, 0.0f}; // Lamp0 key: lightColor*0.9*Brightness + topAdj*|key|, min-white per channel
    float fillColor[3] = {0.0f, 0.0f, 0.0f}; // Lamp1 fill: key*0.4 (pre-topAdj key) + bottomAdj*|fill|, min-white per channel
    float ambientColor[3] = {0.0f, 0.0f, 0.0f}; // AmbientColor uniform value (unified Core ambient spline)
    float lightColor[3] = {0.0f, 0.0f, 0.0f}; // raw lightColor spline value before *0.9*Brightness packing
    float fakeSunDir[3] = {0.0f, 1.0f, 0.0f}; // legacy fake sun (sin sourceAngle, -cos sourceAngle, 0)
    float trueSunDir[3] = {0.0f, 1.0f, 0.0f}; // fake sun rotated by sunOffset about Z x fakeSun
    float moonDir[3] = {0.0f, -1.0f, 0.0f}; // true moon position (old physical selection may pick it; v1 lamps stay sun-keyed, see vera.md)
    bool moonIsOldActiveSource = false; // true when old physical rules would select the moon (trueSun.y <= -0.3); informational in v1
    float ambient[3] = {0.0f, 0.0f, 0.0f}; // ambient spline (exposed; v1 scene shader has no AmbientColor term per task formula)
    float diffuseAmbient[3] = {0.0f, 0.0f, 0.0f}; // diffuseAmbient spline (exposed for later light-grid waves)
    float skyAmbient[3] = {0.0f, 0.0f, 0.0f}; // skyAmbient spline (exposed for later sky/light-grid waves)
    float skyAmbient2[3] = {0.0f, 0.0f, 0.0f}; // skyAmbient2 spline (exposed for later waves)
};

// v1 global specular constants (task formula; old HQ plastic uses specular 0.4/gloss 9 per-material, deferred to R5).
constexpr float kSceneSpecPower = 64.0f; // v1 global specPower pushed in texParams.y
constexpr float kSceneSpecStrength = 0.35f; // v1 global specular strength pushed in texParams.z

// Old LightingParameters::setTime + RenderView::presetLighting packing (research-renderer-oldcode.md R2.2/R2.3), skylightFactor=1 + extraAmbient=0 old defaults.
SunSolution computeSun(const LightingProps& props);

// CLAIM #111 fog globals pack (adapter over Core::packFog; old SceneManager::setFog SceneManager.cpp:1194-1198 verbatim).
struct FogPack {
    float color[3] = {0.75f, 0.75f, 0.75f}; // FogColor rgb (old default grey)
    float params[4] = {0.0f, 0.0f, 100000.0f, 0.0f}; // (0, fogBegin, fogEnd, 1/(fogEnd-fogBegin) or 0 when equal)
};
FogPack computeFogPack(const LightingProps& props);

} // namespace Renderer
} // namespace RobloxPlatform
