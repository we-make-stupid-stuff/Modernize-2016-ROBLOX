// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioViewport.h - central QWidget host: Nora child window, QTimer present tick, resize recreate.
//
//	TODOS: panel hosts live outside the viewport; Vulkan x86 present (Lib32).
// ================================
#pragma once

#ifndef ROBLOX_STUDIO_VULKAN
#define ROBLOX_STUDIO_VULKAN 0 // 1 only when a linkable x86 vulkan-1.lib exists (Lib32); else GL fallback compiles.
#endif

#include "camera/StudioCamera.h"

namespace RobloxPlatform {
namespace Assets {
class AssetResolver; // forward-declared: Qt4 moc cannot parse the C++17 headers behind it
}
namespace Renderer {
class GLRenderer; // forward-declared: full type only in StudioViewport.cpp (Qt4 moc cannot parse DataModel.h nested-namespace behind GLRenderer.h)
}
namespace Runtime {
class Instance;
class Workspace;
}
} // namespace RobloxPlatform

#include "RobloxPlatform/platform/Window.h"

#if ROBLOX_STUDIO_VULKAN
#include "RobloxPlatform/renderer/vulkan/VulkanRenderer.h"
#endif

#include <QtCore/QTimer>
#include <QtGui/QWidget>

#include <chrono>
#include <cstdint>
#include <utility>
#include <vector>

class StudioViewport : public QWidget {
    Q_OBJECT
public:
    explicit StudioViewport(QWidget* parent = 0);
    ~StudioViewport(); // shutdownRenderers()

    // Create the Nora child on this widget's native handle (WA_NativeWindow) and init Vulkan-first/GL-fallback backends.
    bool initializeViewport(RobloxPlatform::Runtime::Workspace* workspace, const RobloxPlatform::Assets::AssetResolver& resolver);

    void start();
    void stop();
    void shutdownRenderers(); // renderers first, then the Nora child window; idempotent

    void setTargetFrames(int frames) { targetFrames_ = frames; }
    void setViewportEnabled(bool enabled) { viewportEnabled_ = enabled; } // false: black child, no GL/Vulkan context or present (call before initializeViewport)
    bool viewportEnabled() const { return viewportEnabled_; }
    void setSelectedInstance(RobloxPlatform::Runtime::Instance* inst) { selectedInstance_ = inst; } // borrowed Explorer selection; caller clears on load/free (raw ptr, overlay is Part-only)
    RobloxPlatform::Runtime::Instance* selectedInstance() const { return selectedInstance_; }
    int presentedFrames() const { return presented_; }
    bool frameFailed() const { return failed_; }
    bool closeRequested() const { return closeRequested_; }
    int lastResult() const { return lastResult_; }
    std::uint32_t frame0ReadbackAvg() const { return frame0ReadbackAvg_; }
    void frame0Center(std::uint8_t outCenter[4]) const;
    const char* backendName() const;
    bool sceneActive() const { return scenePresent_; }
    RobloxPlatform::Platform::NativeWindowHandle nativeHandle() const { return childWindow_.nativeHandle(); }

protected:
    void resizeEvent(QResizeEvent* event);

public Q_SLOTS:
    void onTick();

private:
    enum Backend {
        BackendNone = 0,
        BackendVulkan = 1,
        BackendGl = 2,
        BackendBlack = 3,
    };

    void handleChildInput(const RobloxPlatform::Platform::InputEvent& event);
    void applyPendingResizes();
    bool renderOneFrame(); // true when a frame presented; OOD/failure handled inside
    bool initGlFallback();
    void drawSelectionOverlay(); // GL-only wireframe box over selectedInstance_ when it is a Part (runs via GL pre-swap hook)

    RobloxPlatform::Platform::Window childWindow_; // Nora child, parented to this widget's HWND
#if ROBLOX_STUDIO_VULKAN
    RobloxPlatform::Renderer::VulkanRenderer vulkan_;
#endif
    RobloxPlatform::Renderer::GLRenderer* gl_ = nullptr; // owned: new in ctor, shutdown+delete in shutdownRenderers (null after)
    StudioCamera camera_; // Studio-owned orbit/fly state; feeds setSceneCamera in the scene branch only
    QTimer timer_; // 16 ms tick, started by start()

    RobloxPlatform::Runtime::Workspace* sceneWorkspace_ = nullptr;
    bool scenePresent_ = false;
    Backend backend_ = BackendNone;
    bool viewportEnabled_ = true; // false -> BackendBlack at initialize, tick counts frames without presenting
    RobloxPlatform::Runtime::Instance* selectedInstance_ = nullptr; // borrowed; cleared in shutdownRenderers, fresh viewport per initialize
    float skyClear_[4] = {0.45f, 0.65f, 0.9f, 1.0f}; // Lighting BackgroundColor/Color resolved at initialize, else default sky
    unsigned int overlayProgram_ = 0; // lazily built selection-line shader objects (0 = unbuilt/unavailable)
    unsigned int overlayVao_ = 0;
    unsigned int overlayVbo_ = 0;
    int presented_ = 0;
    int targetFrames_ = 0;
    bool failed_ = false;
    bool closeRequested_ = false;
    int lastResult_ = 0;
    std::uint8_t frame0Center_[4];
    bool centerCaptured_ = false;
    std::uint32_t frame0ReadbackAvg_ = 0;
    std::vector<std::pair<int, int> > pendingResizes_;
    std::pair<int, int> lastResizeSize_;
    std::pair<int, int> lastChildSize_;
    int consecutiveOutOfDate_ = 0;
    std::chrono::steady_clock::time_point lastTick_;
    bool haveLastTick_ = false;
};
