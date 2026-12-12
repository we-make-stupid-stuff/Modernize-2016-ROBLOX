// ================================
// 	ROBLOX ENGINE REWRITE
//
//	LightingMath.h - shared old two-lamp Lighting math (sun/moon solution + Lamp0/Lamp1/Ambient packing).
//
//	TODOS: per-material specular (R5); reconcile table vs Gus GL in agents/vera.md CLAIM #107
// ================================
#pragma once

namespace RobloxPlatform::Core {

// Lighting datamodel subset (old defaults: App/v8datamodel/Lighting.cpp:54-73 + LightingParameters.h:23).
struct LightingProps {
    float clockHours = 14.0f; // hours 0-24 (wraps), old TimeOfDay default 14:00:00
    float latitudeDeg = 41.7333f; // degrees, BROWN_UNIVERSITY_LATITUDE old default
    float brightness = 1.0f; // old Brightness default 1, clamped 0.05..5 in packing
    float colorShiftTop[3] = {0.0f, 0.0f, 0.0f}; // old ColorShift_Top default black
    float colorShiftBottom[3] = {0.0f, 0.0f, 0.0f}; // old ColorShift_Bottom default black
    bool physicallyCorrect = true; // legacy adapter field (default = old physical sun/moon path)
    float fogBegin = 0.0f; // old FogStart default 0 (Lighting.cpp fogStart(0.0f)); appended CLAIM #111
    float fogEnd = 100000.0f; // old FogEnd default 100000 = fog off at scene scales (Lighting.cpp fogEnd(100000.0f))
    float fogColor[3] = {0.75f, 0.75f, 0.75f}; // old FogColor default (0.75,0.75,0.75) (Lighting.cpp fogColor(0.75f,0.75f,0.75f))
};

// computeSunSolution() result: sunDir is the active-source direction TO the sun/moon (old lightDirection).
struct SunSolution {
    float sunDir[3] = {0.0f, 1.0f, 0.0f}; // active source (true sun, or true moon when trueSun.y <= -0.3)
    float keyColor[3] = {0.0f, 0.0f, 0.0f}; // Lamp0 key packed (sunColor*GB + topAdj*|key|, min-white)
    float fillColor[3] = {0.0f, 0.0f, 0.0f}; // Lamp1 fill packed (key*0.4 pre-topAdj + bottomAdj*|fill|, min-white)
    float ambientColor[3] = {0.0f, 0.0f, 0.0f}; // AmbientColor uniform value (unified: ambient spline; see vera.md #107)
    bool isMoon = false; // true when the moon is the active source (old physical/fake selection)
    float lightColor[3] = {0.0f, 0.0f, 0.0f}; // raw lightColor spline before *0.9*GB packing
    float ambient[3] = {0.0f, 0.0f, 0.0f}; // raw ambient spline (== ambientColor in the unified model)
    float diffuseAmbient[3] = {0.0f, 0.0f, 0.0f}; // billboard spline (old LightingParameters.h:45-49), exposed raw
    float skyAmbient[3] = {0.0f, 0.0f, 0.0f}; // skyAmbient spline (old Sky.cpp skyColor)
    float skyAmbient2[3] = {0.0f, 0.0f, 0.0f}; // skyAmbient2 spline (old Sky.cpp skyColor2)
    float fakeSunDir[3] = {0.0f, 1.0f, 0.0f}; // legacy fake sun (sin sourceAngle, -cos sourceAngle, 0)
    float trueSunDir[3] = {0.0f, 1.0f, 0.0f}; // fake sun rotated by sunOffset about Z x fakeSun
    float moonDir[3] = {0.0f, -1.0f, 0.0f}; // true moon position
};

// Old LightingParameters::setTime + RenderView::presetLighting packing, skylightFactor=1 + extraAmbient=0 defaults.
SunSolution computeSunSolution(const LightingProps& props);

// CLAIM #111 fog globals pack, verbatim old SceneManager::setFog (SceneManager.cpp:1194-1198):
// FogColor = color; FogParams = Vector4(0, rangeBegin, rangeEnd, rangeBegin!=rangeEnd ? 1/(rangeEnd-rangeBegin) : 0).
// Shader use (old default.hlsl:96/:314/:323): fogAlpha = saturate((FogParams.z - viewW) * FogParams.w), applied LAST as lerp(FogColor, color, fogAlpha).
struct FogPack {
    float color[3] = {0.75f, 0.75f, 0.75f}; // FogColor rgb (old default grey)
    float params[4] = {0.0f, 0.0f, 100000.0f, 0.0f}; // (0, fogBegin, fogEnd, 1/(fogEnd-fogBegin) or 0 when equal)
};
FogPack packFog(const LightingProps& props); // raw stored values, no clamping (old Lighting fog setters store as given)

} // namespace RobloxPlatform::Core
