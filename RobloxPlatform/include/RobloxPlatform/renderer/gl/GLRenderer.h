// ================================
// 	ROBLOX ENGINE REWRITE
//
//	GLRenderer.h - GL skeleton: WGL context + clear/triangle proof + scene path
//
//	TODOS: resize handling, FBO path, real device contract (see agents/gus.md)
// ================================
#pragma once

#include "RobloxPlatform/platform/Input.h"
#include "RobloxPlatform/runtime/DataModel.h" // Runtime::Workspace (scene parts)

#include <cstdint>
#include <functional>
#include <string>

namespace RobloxPlatform {
namespace Renderer {

class GLRenderer {
public:
    static constexpr float kClearColor[4] = {0.2f, 0.4f, 0.8f, 1.0f};
    static constexpr float kTriangleColor[4] = {1.0f, 0.0f, 0.0f, 1.0f};

    GLRenderer();
    ~GLRenderer(); // shutdown()

    GLRenderer(const GLRenderer&) = delete;
    GLRenderer& operator=(const GLRenderer&) = delete;

    // WGL context on provided window.
    bool createContext(Platform::NativeWindowHandle window);

    // Clear + one triangle + readback; prints the GUS_SKELETON proof line.
    bool runSkeletonProof();

    // Double-buffered WGL present context on provided window; current on return.
    bool createPresentContext(void* hwnd);

    // Clear + triangle to back buffer, optional pre-swap readback, then SwapBuffers.
    bool presentClearTriangle(const float clear[4], std::uint8_t* outCenterRGBA = nullptr, std::uint8_t* outCornerRGBA = nullptr);

    // Release present context + DC; idempotent (same teardown as shutdown()).
    void destroyContext();

    // Scene part cap per frame (clamped + logged in renderSceneFrame).
    static constexpr std::uint32_t kMaxSceneParts = 512;

    // One presented scene frame: each Workspace Part as a sun-shaded box on the default framebuffer; centre readback only when requested.
    bool renderSceneFrame(const Runtime::Workspace* workspace, const float clearColor[4], std::uint8_t* outCenterRGBA = nullptr);

    // GL-suffixed alias of renderSceneFrame (Studio callers); same pre-swap centre readback.
    bool renderSceneFrameGL(const Runtime::Workspace* workspace, const float clearColor[4], std::uint8_t* outCenterRGBA = nullptr);

    // Stored scene camera (eye/target/fovYDeg); used by renderSceneFrame, defaults eye(24,18,24) target origin fov 60.
    void setSceneCamera(const float eye[3], const float target[3], float fovYDeg);
    void getSceneCamera(float eye[3], float target[3], float* outFovYDeg) const;

    // GL-suffixed alias of setSceneCamera; stored camera is used by the next renderSceneFrame.
    void setSceneCameraGL(const float eye[3], const float target[3], float fovYDeg);

    // Lighting clock (hours, wrapped [0,24) on set; default 14 = old Lighting TimeOfDay default); drives sun/moon dir + two-lamp packing in renderSceneFrame and the sky glow dir (Vera-mirror API name).
    void setLightingClockTime(float hours);
    float getLightingClockTime() const { return lightingClockTime_; }

    // Fog range/color (old Lighting defaults FogColor .75 grey/FogStart 0/FogEnd 100000 = effectively off); packed (0,begin,end,1/(end-begin)) per old SceneManager::setFog, lerp last in scene FS (CLAIM #110 fallback names: Vera R3 not landed at start, see agents/gus.md).
    void setFogBegin(float begin);
    void setFogEnd(float end);
    void setFogColor(const float color[3]);
    float getFogBegin() const { return fogBegin_; }
    float getFogEnd() const { return fogEnd_; }
    void getFogColor(float outColor[3]) const;

    // Global shadows toggle (default off = lit factor 1; old Lighting GlobalShadows default false); when on, single-tap old shadowStep factor applies to Lamp0 diffuse+specular only (CLAIM #112 name per task - Vera R4 not landed, see agents/gus.md).
    void setGlobalShadows(bool enabled);
    bool getGlobalShadows() const { return globalShadows_; }

    // Pre-swap overlay hook: stored callable runs after draw+readback, immediately before SwapBuffers (scene leaves depth on/write on, triangle leaves depth off); hook must save/restore every GL state it touches manually (core profile: no glPushAttrib) and must not throw; nullptr clears, shutdown() clears.
    void setPreSwapHook(std::function<void()> hook);
    bool hasPreSwapHook() const { return static_cast<bool>(preSwapHook_); }

    // Delete GL objects/context, release DC; idempotent.
    void shutdown();

    bool isInitialized() const { return contextCreated_; }
    const std::string& glVersion() const { return glVersion_; }
    const std::string& glVendor() const { return glVendor_; }
    std::int32_t glMajorVersion() const { return glMajor_; }
    std::int32_t glMinorVersion() const { return glMinor_; }
    bool lastProofResult() const { return lastResult_; }
    const std::uint8_t* lastClear() const { return lastClear_; }
    const std::uint8_t* lastTriCenter() const { return lastTriCenter_; }
    const std::uint8_t* lastPresentCenter() const { return lastPresentCenter_; }
    const std::uint8_t* lastPresentCorner() const { return lastPresentCorner_; }
    const std::uint8_t* lastSceneCenter() const { return lastSceneCenter_; }
    bool hasStudTexture() const { return studTexLoaded_; } // loaded by renderSceneFrame's texture upload (0 dims = procedural fallback)
    int studTextureWidth() const { return studTexW_; }
    int studTextureHeight() const { return studTexH_; }
    bool hasSkyCubemap() const { return skyCubeLoaded_; } // GL_TEXTURE_CUBE_MAP sky upload (false = gradient fallback)
    int skyCubemapFaceSize() const { return skyCubeSize_; }

private:
    bool createContextInternal(Platform::NativeWindowHandle window, bool requireDoubleBuffer);

    void* impl_ = nullptr; // Win32 TU owns the real layout
    bool contextCreated_ = false;

    std::string glVersion_;
    std::string glVendor_;
    std::int32_t glMajor_ = 0;
    std::int32_t glMinor_ = 0;

    std::uint8_t lastClear_[4] = {0, 0, 0, 0};
    std::uint8_t lastTriCenter_[4] = {0, 0, 0, 0};
    std::uint8_t lastPresentCenter_[4] = {0, 0, 0, 0};
    std::uint8_t lastPresentCorner_[4] = {0, 0, 0, 0};
    std::uint8_t lastSceneCenter_[4] = {0, 0, 0, 0};
    bool studTexLoaded_ = false;
    int studTexW_ = 0;
    int studTexH_ = 0;
    bool skyCubeLoaded_ = false;
    int skyCubeSize_ = 0;
    float sceneCameraEye_[3] = {24.0f, 18.0f, 24.0f}; // setSceneCamera storage (wave-3)
    float sceneCameraTarget_[3] = {0.0f, 0.0f, 0.0f};
    float sceneCameraFovYDeg_ = 60.0f;
    float lightingClockTime_ = 14.0f; // setLightingClockTime storage (hours, wrapped)
    float fogBegin_ = 0.0f; // setFogBegin storage (old FogStart default)
    float fogEnd_ = 100000.0f; // setFogEnd storage (old FogEnd default; huge = fog off)
    float fogColor_[3] = {0.75f, 0.75f, 0.75f}; // setFogColor storage (old FogColor default)
    bool globalShadows_ = false; // setGlobalShadows storage (default off, old Lighting default)
    std::function<void()> preSwapHook_; // empty = no hook; run in renderSceneFrame/presentClearTriangle before SwapBuffers
    bool lastResult_ = false;
};

} // namespace Renderer
} // namespace RobloxPlatform
