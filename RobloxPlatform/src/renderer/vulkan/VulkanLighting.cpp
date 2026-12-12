// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanLighting.cpp - thin Vulkan adapter over Core LightingMath (all sun/lamp math lives in Core once).
//
//	TODOS: per-material specular (R5); reconcile table in agents/vera.md CLAIM #107
// ================================
#include "RobloxPlatform/renderer/vulkan/VulkanLighting.h"
#include "RobloxPlatform/core/LightingMath.h"

namespace RobloxPlatform {
namespace Renderer {

SunSolution computeSun(const LightingProps& props) { // legacy entry point: forwards to Core computeSunSolution and re-spells fields
    Core::LightingProps coreProps{};
    coreProps.clockHours = props.clockTime;
    coreProps.latitudeDeg = props.geographicLatitude;
    coreProps.brightness = props.brightness;
    for (int c = 0; c < 3; ++c) { coreProps.colorShiftTop[c] = props.colorShiftTop[c]; coreProps.colorShiftBottom[c] = props.colorShiftBottom[c]; coreProps.fogColor[c] = props.fogColor[c]; } // CLAIM #111 fog fields forwarded
    coreProps.physicallyCorrect = props.physicallyCorrect;
    coreProps.fogBegin = props.fogBegin; coreProps.fogEnd = props.fogEnd;
    const Core::SunSolution core = Core::computeSunSolution(coreProps);
    SunSolution out{};
    for (int c = 0; c < 3; ++c) {
        out.sunDirWorld[c] = core.sunDir[c];
        out.sunColor[c] = core.keyColor[c];
        out.fillColor[c] = core.fillColor[c];
        out.ambientColor[c] = core.ambientColor[c];
        out.lightColor[c] = core.lightColor[c];
        out.fakeSunDir[c] = core.fakeSunDir[c];
        out.trueSunDir[c] = core.trueSunDir[c];
        out.moonDir[c] = core.moonDir[c];
        out.ambient[c] = core.ambient[c];
        out.diffuseAmbient[c] = core.diffuseAmbient[c];
        out.skyAmbient[c] = core.skyAmbient[c];
        out.skyAmbient2[c] = core.skyAmbient2[c];
    }
    out.moonIsOldActiveSource = core.isMoon;
    return out;
}

FogPack computeFogPack(const LightingProps& props) { // CLAIM #111: forwards to Core::packFog (old SceneManager::setFog pack, SceneManager.cpp:1194-1198)
    Core::LightingProps coreProps{};
    coreProps.fogBegin = props.fogBegin; coreProps.fogEnd = props.fogEnd;
    for (int c = 0; c < 3; ++c) coreProps.fogColor[c] = props.fogColor[c];
    const Core::FogPack core = Core::packFog(coreProps);
    FogPack out{};
    for (int c = 0; c < 3; ++c) out.color[c] = core.color[c];
    for (int c = 0; c < 4; ++c) out.params[c] = core.params[c];
    return out;
}

} // namespace Renderer
} // namespace RobloxPlatform
