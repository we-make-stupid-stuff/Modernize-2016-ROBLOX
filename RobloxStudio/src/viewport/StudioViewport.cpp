// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioViewport.cpp - central QWidget host: Nora child window, QTimer present tick, resize recreate.
//
//	TODOS: panel hosts live outside the viewport; Vulkan x86 present (Lib32).
// ================================
#include "viewport/StudioViewport.h"

#include "app/StudioApp.h"

#include "RobloxPlatform/assets/AssetResolver.h"
#include "RobloxPlatform/renderer/gl/GLRenderer.h" // full GLRenderer type lives in this TU only (moc-safe header)

#include <QtCore/QObject>
#include <QtGui/QApplication>
#include <QtGui/QResizeEvent>

#if defined(_WIN32)
#include <windows.h> // SetClassLongPtr/GCLP_HBRUSH black paint for the disabled viewport
#endif

#if defined(__has_include) && __has_include(<glad/glad.h>)
#include <glad/glad.h>
#define STUDIO_GL_OVERLAY 1 // glad headers are PRIVATE to RendererGL in CMake: central build compiles the overlay draw out (jude.md #86 gap)
#endif

#include <cmath>
#include <cstring>
#include <optional>
#include <variant>

namespace {

using RobloxPlatform::Assets::AssetResolver;
using RobloxPlatform::Platform::InputEvent;
using RobloxPlatform::Platform::InputEventType;
using RobloxPlatform::Platform::Window;
using RobloxPlatform::Platform::WindowDesc;
using RobloxPlatform::Platform::WindowKind;
using RobloxPlatform::Runtime::Color3;
using RobloxPlatform::Runtime::Instance;
using RobloxPlatform::Runtime::Value;
using RobloxPlatform::Runtime::Workspace;

constexpr const char* kViewportTitle = "RobloxStudioViewport";
constexpr float kSkyClear[4] = {0.45f, 0.65f, 0.9f, 1.0f}; // default 2016 sky (Pia shell shape)
constexpr int kTimerMs = 16;

// Lighting BackgroundColor (else Color) Color3 prop -> sky rgba; false when absent/not Color3 (mirrors Pia PlaceSession).
bool resolveLightingSky(Instance* root, float sky[4]) {
    if (root == nullptr) {
        return false;
    }
    Instance* lighting = root->findFirstChildOfClass("Lighting");
    if (lighting == nullptr) {
        return false;
    }
    const Value* value = lighting->getProperty("BackgroundColor");
    if (value == nullptr || !std::holds_alternative<Color3>(*value)) {
        value = lighting->getProperty("Color");
    }
    if (value == nullptr || !std::holds_alternative<Color3>(*value)) {
        return false;
    }
    const Color3 color = std::get<Color3>(*value);
    sky[0] = color.r;
    sky[1] = color.g;
    sky[2] = color.b;
    sky[3] = 1.0f;
    return true;
}

#if defined(STUDIO_GL_OVERLAY)
// Column-major mat4 multiply, mirroring GLRenderer scene math (makeSceneViewProjGL).
void overlayMatMultiply(float out[16], const float a[16], const float b[16]) {
    float r[16] = {};
    for (int c = 0; c < 4; ++c) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[k * 4 + row] * b[c * 4 + k];
            }
            r[c * 4 + row] = sum;
        }
    }
    std::memcpy(out, r, sizeof(r));
}

// lookAt(eye,target,+Y up) * perspRH-no(fov, near 1, far 200), column-major (mirrors Gus makeSceneViewProjGL).
void overlayViewProj(float out[16], float aspect, const float eye[3], const float target[3], float fovYDeg) {
    const float up[3] = {0.0f, 1.0f, 0.0f};
    float zAxis[3] = {eye[0] - target[0], eye[1] - target[1], eye[2] - target[2]};
    float xAxis[3] = {up[1] * zAxis[2] - up[2] * zAxis[1], up[2] * zAxis[0] - up[0] * zAxis[2], up[0] * zAxis[1] - up[1] * zAxis[0]};
    float yAxis[3] = {0.0f, 0.0f, 0.0f};
    auto normalize3 = [](float v[3]) { const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (len > 0.0f) for (int i = 0; i < 3; ++i) v[i] /= len; return len; };
    if (normalize3(zAxis) <= 0.0f) { zAxis[0] = 0.0f; zAxis[1] = 0.0f; zAxis[2] = 1.0f; }
    if (normalize3(xAxis) <= 0.0f) { xAxis[0] = 1.0f; xAxis[1] = 0.0f; xAxis[2] = 0.0f; }
    yAxis[0] = zAxis[1] * xAxis[2] - zAxis[2] * xAxis[1];
    yAxis[1] = zAxis[2] * xAxis[0] - zAxis[2] * xAxis[1];
    yAxis[2] = zAxis[0] * xAxis[1] - zAxis[0] * xAxis[2];
    float view[16] = {};
    float persp[16] = {};
    const float axes[3][3] = {{xAxis[0], xAxis[1], xAxis[2]}, {yAxis[0], yAxis[1], yAxis[2]}, {zAxis[0], zAxis[1], zAxis[2]}};
    for (int row = 0; row < 3; ++row) {
        float dot = 0.0f;
        for (int c = 0; c < 3; ++c) { view[c * 4 + row] = axes[row][c]; dot += axes[row][c] * eye[c]; }
        view[12 + row] = -dot;
    }
    view[15] = 1.0f;
    const float fovRad = (fovYDeg > 0.0f && fovYDeg < 180.0f) ? fovYDeg * 0.0174532925f : 1.04719755f;
    const float foc = 1.0f / std::tan(fovRad * 0.5f);
    persp[0] = foc / aspect;
    persp[5] = foc;
    persp[10] = (200.0f + 1.0f) / (1.0f - 200.0f);
    persp[11] = -1.0f;
    persp[14] = (2.0f * 200.0f * 1.0f) / (1.0f - 200.0f);
    overlayMatMultiply(out, persp, view);
}

// One overlay shader stage; nonzero handle on compile success, 0 on failure.
GLuint compileOverlayShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}
#endif

} // namespace

StudioViewport::StudioViewport(QWidget* parent)
    : QWidget(parent), lastResizeSize_(0, 0), lastChildSize_(0, 0) {
    gl_ = new RobloxPlatform::Renderer::GLRenderer;
    setAttribute(Qt::WA_NativeWindow); // winId() below must be a real HWND for the Nora child
    timer_.setInterval(kTimerMs);
    QObject::connect(&timer_, SIGNAL(timeout()), this, SLOT(onTick())); // QT_NO_KEYWORDS: SIGNAL/SLOT macros still work
    frame0Center_[0] = 0;
    frame0Center_[1] = 0;
    frame0Center_[2] = 0;
    frame0Center_[3] = 0;
}

StudioViewport::~StudioViewport() {
    shutdownRenderers();
}

void StudioViewport::start() {
    haveLastTick_ = false;
    timer_.start();
}

void StudioViewport::stop() {
    timer_.stop();
}

const char* StudioViewport::backendName() const {
    if (!viewportEnabled_ || backend_ == BackendBlack) {
        return "black";
    }
    return backend_ == BackendVulkan ? "vulkan" : (backend_ == BackendGl ? "gl" : "none");
}

void StudioViewport::frame0Center(std::uint8_t outCenter[4]) const {
    for (int i = 0; i < 4; ++i) {
        outCenter[i] = frame0Center_[i];
    }
}

void StudioViewport::handleChildInput(const InputEvent& event) {
    if (event.type == InputEventType::Resize) {
        if (event.width > 0 && event.height > 0) {
            pendingResizes_.push_back(std::make_pair(event.width, event.height));
        }
        return;
    }
    if (event.type == InputEventType::CloseRequested) {
        closeRequested_ = true;
        return;
    }
    camera_.applyInputEvent(event); // drag/wheel/held keys are Studio camera input only
}

void StudioViewport::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int w = event->size().width();
    const int h = event->size().height();
    if (w <= 0 || h <= 0 || !childWindow_.isValid()) {
        return;
    }
    if (w != lastChildSize_.first || h != lastChildSize_.second) {
        childWindow_.setSize(w, h); // raw Win32 child does not follow Qt layout on its own
        lastChildSize_ = std::make_pair(w, h);
        pendingResizes_.push_back(std::make_pair(w, h));
    }
}

bool StudioViewport::initGlFallback() {
    if (gl_ == nullptr || !gl_->createPresentContext(childWindow_.nativeHandle())) {
        studioLog("gl viewport unavailable");
        return false;
    }
    backend_ = BackendGl;
    gl_->setPreSwapHook([this] { drawSelectionOverlay(); }); // Gus pre-swap hook: overlay draws inside the frame before SwapBuffers (both GL paths)
#if ROBLOX_STUDIO_VULKAN
    studioLog("gl viewport (vulkan init failed)");
#else
    studioLog("gl viewport (vulkan x86 unavailable)");
#endif
    return true;
}

bool StudioViewport::initializeViewport(Workspace* workspace, const AssetResolver& resolver) {
    sceneWorkspace_ = workspace;
    if (workspace != nullptr) { // Lighting is a DataModel child (workspace parent), mirroring Pia resolveLightingSky
        float resolved[4] = {skyClear_[0], skyClear_[1], skyClear_[2], skyClear_[3]};
        if (resolveLightingSky(workspace->parent(), resolved)) {
            for (int i = 0; i < 4; ++i) {
                skyClear_[i] = resolved[i];
            }
        }
    }
    const int w = width() > 0 ? width() : 800;
    const int h = height() > 0 ? height() : 600;

    WindowDesc desc;
    desc.kind = WindowKind::Child;
    desc.parent = static_cast<void*>(winId()); // central WA_NativeWindow HWND; child visible=true is invisible while the top level is hidden
    desc.title = kViewportTitle;
    desc.x = 0;
    desc.y = 0;
    desc.width = w;
    desc.height = h;
    desc.visible = true;

    childWindow_.setInputCallback([this](const InputEvent& event) { handleChildInput(event); });
    if (!childWindow_.create(desc)) {
        studioLog("viewport create failed");
        return false;
    }
    pendingResizes_.clear(); // initial Resize from create(): backend init below reads the current client rect
    lastChildSize_ = std::make_pair(w, h);
    lastResizeSize_ = std::make_pair(w, h);

    if (!viewportEnabled_) {
        backend_ = BackendBlack; // no GL/Vulkan context is created in this mode
#if defined(_WIN32)
        if (childWindow_.nativeHandle() != nullptr) {
            SetClassLongPtr(static_cast<HWND>(childWindow_.nativeHandle()), GCLP_HBRBACKGROUND, (LONG_PTR)GetStockObject(BLACK_BRUSH)); // SDK name for the class-brush index (no GCLP_HBRUSH in winuser.h)
        }
#endif
        studioLog("viewport black (rendering off)");
        return true;
    }

#if ROBLOX_STUDIO_VULKAN
    bool vulkanOk = true;
    int stageResult = static_cast<int>(vulkan_.createInstance());
    const char* stageName = "createInstance";
    if (stageResult == VK_SUCCESS) {
        stageResult = static_cast<int>(vulkan_.createDevice());
        stageName = "createDevice";
    }
    if (stageResult == VK_SUCCESS) {
        stageResult = static_cast<int>(vulkan_.createSurface(childWindow_.nativeHandle()));
        stageName = "createSurface";
    }
    if (stageResult == VK_SUCCESS) {
        stageResult = static_cast<int>(vulkan_.createSwapchain());
        stageName = "createSwapchain";
    }
    if (stageResult != 0) {
        studioLog(studioFormat("vulkan unavailable stage=%s result=%d", stageName, stageResult));
        vulkan_.shutdown();
        vulkanOk = false;
    }
    if (vulkanOk) {
        backend_ = BackendVulkan;
        studioLog(studioFormat("vulkan swapchain extent=%ux%u format=%d presentCapable=%s", vulkan_.swapchainExtent().width, vulkan_.swapchainExtent().height, static_cast<int>(vulkan_.swapchainFormat()), vulkan_.isPresentCapable() ? "true" : "false"));
        if (sceneWorkspace_ != nullptr) {
            const std::optional<std::filesystem::path> sceneVsPath = resolver.resolve("shaders/scene_vs.spv");
            const std::optional<std::filesystem::path> scenePsPath = resolver.resolve("shaders/scene_ps.spv");
            if (sceneVsPath.has_value() && scenePsPath.has_value()) {
                float eye[3] = {0.0f, 0.0f, 0.0f};
                float target[3] = {0.0f, 0.0f, 0.0f};
                camera_.eye(eye);
                camera_.target(target);
                vulkan_.setSceneCamera(eye, target, camera_.fovYDeg()); // Studio camera owns the values; renderer only stores them
                const int pipelineResult = static_cast<int>(vulkan_.createScenePresentPipeline(sceneVsPath->string().c_str(), scenePsPath->string().c_str()));
                if (pipelineResult == VK_SUCCESS) {
                    scenePresent_ = true;
                    studioLog(studioFormat("vulkan scene pipeline vs=%s ps=%s", sceneVsPath->string().c_str(), scenePsPath->string().c_str()));
                } else {
                    studioLog(studioFormat("vulkan scene unavailable stage=createScenePresentPipeline result=%d - clear loop", pipelineResult));
                }
            } else {
                studioLog("vulkan scene unavailable (spv missing) - clear loop");
            }
        }
        return true;
    }
#endif
    return initGlFallback();
}

void StudioViewport::applyPendingResizes() {
    for (std::size_t i = 0; i < pendingResizes_.size(); ++i) {
        const int w = pendingResizes_[i].first;
        const int h = pendingResizes_[i].second;
        if (w <= 0 || h <= 0 || pendingResizes_[i] == lastResizeSize_) {
            continue;
        }
        lastResizeSize_ = pendingResizes_[i];
        if (!viewportEnabled_ || backend_ == BackendBlack) {
            continue; // drained no-op in black mode (no swapchain to recreate, no gl log)
        }
#if ROBLOX_STUDIO_VULKAN
        if (backend_ == BackendVulkan) {
            const int resizeResult = static_cast<int>(vulkan_.recreateSwapchain(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)));
            studioLog(studioFormat("resize %dx%d recreated result=%d", w, h, resizeResult));
            continue;
        }
#endif
        studioLog(studioFormat("resize %dx%d gl viewport (no swapchain)", w, h));
    }
    pendingResizes_.clear();
}

bool StudioViewport::renderOneFrame() {
    if (!viewportEnabled_ || backend_ == BackendBlack) {
        ++presented_; // frames still counted; no GL/Vulkan present call in black mode
        return true;
    }
#if ROBLOX_STUDIO_VULKAN
    if (backend_ == BackendVulkan) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        const float frameDt = haveLastTick_ ? static_cast<float>(std::chrono::duration<double>(now - lastTick_).count()) : 0.0f;
        lastTick_ = now;
        haveLastTick_ = true;
        int result = 0;
        if (scenePresent_) {
            camera_.stepCamera(frameDt);
            float eye[3] = {0.0f, 0.0f, 0.0f};
            float target[3] = {0.0f, 0.0f, 0.0f};
            camera_.eye(eye);
            camera_.target(target);
            vulkan_.setSceneCamera(eye, target, camera_.fovYDeg());
            std::uint8_t centerOut[4] = {0, 0, 0, 0};
            result = static_cast<int>(vulkan_.renderSceneFrame(sceneWorkspace_, kSkyClear, presented_ == 0 ? centerOut : nullptr));
            if ((result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) && presented_ == 0 && !centerCaptured_) { // frame-0 centre only
                for (int c = 0; c < 4; ++c) {
                    frame0Center_[c] = centerOut[c];
                }
                centerCaptured_ = true;
            }
        } else {
            RobloxPlatform::Renderer::ClearColor clearColor;
            clearColor.r = kSkyClear[0];
            clearColor.g = kSkyClear[1];
            clearColor.b = kSkyClear[2];
            clearColor.a = kSkyClear[3];
            std::uint32_t avgOut = 0;
            result = static_cast<int>(vulkan_.renderClearFrame(clearColor, presented_ == 0 ? &avgOut : nullptr));
            if ((result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) && presented_ == 0) {
                frame0ReadbackAvg_ = avgOut;
            }
        }
        lastResult_ = result;
        if (result == VK_ERROR_OUT_OF_DATE_KHR) { // OOD safety net: recreate now, retry next tick, frame not counted
            if (consecutiveOutOfDate_ == 0) {
                studioLog("swapchain out of date - recreating");
            }
            ++consecutiveOutOfDate_;
            const int recreateResult = static_cast<int>(vulkan_.recreateSwapchain(0, 0)); // 0x0 = child client rect; stored .spv paths lazy-rebuild
            if (recreateResult != VK_SUCCESS && recreateResult != VK_SUBOPTIMAL_KHR) {
                return false; // zero extent/minimized: retry next tick (16 ms timer paces, no sleep in the GUI tick)
            }
            if (consecutiveOutOfDate_ > 60) {
                failed_ = true;
                studioLog("viewport frame failed backend=vulkan reason=out-of-date");
                qApp->quit();
            }
            return false;
        }
        if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) {
            consecutiveOutOfDate_ = 0;
            ++presented_;
            return true;
        }
        failed_ = true;
        studioLog(studioFormat("viewport frame failed backend=vulkan result=%d", result));
        qApp->quit();
        return false;
    }
#endif
    if (backend_ == BackendGl) {
        if (sceneWorkspace_ != nullptr) { // GL scene path (Gus wave-3): sun-shaded parts, camera stepped like the Vulkan branch
            const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
            const float frameDt = haveLastTick_ ? static_cast<float>(std::chrono::duration<double>(now - lastTick_).count()) : 0.0f;
            lastTick_ = now;
            haveLastTick_ = true;
            camera_.stepCamera(frameDt);
            float eye[3] = {0.0f, 0.0f, 0.0f};
            float target[3] = {0.0f, 0.0f, 0.0f};
            camera_.eye(eye);
            camera_.target(target);
            gl_->setSceneCamera(eye, target, camera_.fovYDeg());
            std::uint8_t centerOut[4] = {0, 0, 0, 0};
            const bool ok = gl_->renderSceneFrame(sceneWorkspace_, skyClear_, presented_ == 0 ? centerOut : nullptr);
            if (!ok) {
                failed_ = true;
                studioLog("viewport frame failed backend=gl");
                qApp->quit();
                return false;
            }
            if (presented_ == 0 && !centerCaptured_) {
                for (int c = 0; c < 4; ++c) {
                    frame0Center_[c] = centerOut[c];
                }
                centerCaptured_ = true;
            }
            // selection overlay draws via the GL pre-swap hook inside renderSceneFrame (no post-frame draw)
            lastResult_ = 0;
            ++presented_;
            return true;
        }
        std::uint8_t centerOut[4] = {0, 0, 0, 0};
        std::uint8_t cornerOut[4] = {0, 0, 0, 0};
        const bool ok = gl_->presentClearTriangle(kSkyClear, presented_ == 0 ? centerOut : nullptr, presented_ == 0 ? cornerOut : nullptr);
        if (!ok) {
            failed_ = true;
            studioLog("viewport frame failed backend=gl");
            qApp->quit();
            return false;
        }
        if (presented_ == 0 && !centerCaptured_) {
            for (int c = 0; c < 4; ++c) {
                frame0Center_[c] = centerOut[c];
            }
            centerCaptured_ = true;
        }
        lastResult_ = 0;
        ++presented_;
        return true;
    }
    return false;
}

void StudioViewport::drawSelectionOverlay() {
#if defined(STUDIO_GL_OVERLAY)
    if (gl_ == nullptr || !gl_->isInitialized() || selectedInstance_ == nullptr || selectedInstance_->className() != "Part") {
        return; // GL-only, Part-only v1 (other classes and no-selection draw nothing)
    }
    if (lastChildSize_.first <= 0 || lastChildSize_.second <= 0) {
        return;
    }
#if defined(ROBLOX_TEST_MODES)
    static bool hookLogged = false;
    if (!hookLogged) { // first drawn overlay frame only (TestModes builds; silent otherwise)
        hookLogged = true;
        studioLog("overlay hook fired");
    }
#endif
    if (overlayProgram_ == 0) { // build once per context: line shader + VAO/VBO
        const char* kOverlayVertex = "#version 330 core\nlayout(location = 0) in vec3 position;\nuniform mat4 uViewProj;\nvoid main() { gl_Position = uViewProj * vec4(position, 1.0); }\n";
        const char* kOverlayFragment = "#version 330 core\nuniform vec3 uColor;\nout vec4 color;\nvoid main() { color = vec4(uColor, 1.0); }\n";
        GLuint vs = compileOverlayShader(GL_VERTEX_SHADER, kOverlayVertex);
        GLuint fs = compileOverlayShader(GL_FRAGMENT_SHADER, kOverlayFragment);
        if (vs == 0 || fs == 0) {
            return;
        }
        GLuint program = glCreateProgram();
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glLinkProgram(program);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint linked = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) {
            glDeleteProgram(program);
            return;
        }
        GLuint vao = 0;
        GLuint vbo = 0;
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(0);
        glBindVertexArray(0);
        overlayProgram_ = program;
        overlayVao_ = vao;
        overlayVbo_ = vbo;
    }
    const RobloxPlatform::Runtime::CFrame cf = selectedInstance_->partCFrame();
    const RobloxPlatform::Runtime::Vec3 sz = selectedInstance_->partSize();
    float corners[8][3] = {};
    for (int i = 0; i < 8; ++i) { // pos + R*(+-size/2), row-major rotation (mirrors makeSceneModelGL T*R*S)
        const float lx = ((i & 1) ? 0.5f : -0.5f) * sz.x;
        const float ly = ((i & 2) ? 0.5f : -0.5f) * sz.y;
        const float lz = ((i & 4) ? 0.5f : -0.5f) * sz.z;
        corners[i][0] = cf.position.x + cf.rotation[0] * lx + cf.rotation[1] * ly + cf.rotation[2] * lz;
        corners[i][1] = cf.position.y + cf.rotation[3] * lx + cf.rotation[4] * ly + cf.rotation[5] * lz;
        corners[i][2] = cf.position.z + cf.rotation[6] * lx + cf.rotation[7] * ly + cf.rotation[8] * lz;
    }
    const int edges[12][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7}, {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    float verts[24][3] = {};
    for (int e = 0; e < 12; ++e) {
        for (int end = 0; end < 2; ++end) {
            for (int axis = 0; axis < 3; ++axis) {
                verts[e * 2 + end][axis] = corners[edges[e][end]][axis];
            }
        }
    }
    float eye[3] = {0.0f, 0.0f, 0.0f};
    float target[3] = {0.0f, 0.0f, 0.0f};
    camera_.eye(eye);
    camera_.target(target);
    float viewProj[16] = {};
    overlayViewProj(viewProj, static_cast<float>(lastChildSize_.first) / static_cast<float>(lastChildSize_.second), eye, target, camera_.fovYDeg());
    glBindVertexArray(overlayVao_);
    glBindBuffer(GL_ARRAY_BUFFER, overlayVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
    glUseProgram(overlayProgram_);
    glUniformMatrix4fv(glGetUniformLocation(overlayProgram_, "uViewProj"), 1, GL_FALSE, viewProj);
    glUniform3f(glGetUniformLocation(overlayProgram_, "uColor"), 0.0f, 176.0f / 255.0f, 240.0f / 255.0f); // cyan #00B0F0
    glEnable(GL_DEPTH_TEST); // depth test ON (task); write off so lines never occlude the part itself
    glDepthFunc(GL_LESS);
    glDepthMask(GL_FALSE);
    glDrawArrays(GL_LINES, 0, 24);
    glDepthMask(GL_TRUE);
    glBindVertexArray(0);
    glUseProgram(0);
    // Contract: runs inside renderSceneFrame/presentClearTriangle pre-SwapBuffers with scene depth state on; depth write restored above.
#else
    // No glad headers in this build (PRIVATE to RendererGL in CMake): overlay draw compiled out, selection plumbing still runs.
#endif
}

void StudioViewport::onTick() {
    if (!childWindow_.isValid() || failed_) {
        return;
    }
    if (!childWindow_.processEvents()) {
        closeRequested_ = true; // backend quit posted
    }
    const int cw = width();
    const int ch = height();
    if (cw > 0 && ch > 0 && (cw != lastChildSize_.first || ch != lastChildSize_.second)) {
        childWindow_.setSize(cw, ch); // belt-and-braces sync if resizeEvent was coalesced away
        lastChildSize_ = std::make_pair(cw, ch);
        pendingResizes_.push_back(std::make_pair(cw, ch));
    }
    applyPendingResizes();
    if (closeRequested_) {
        qApp->quit();
        return;
    }
    renderOneFrame();
    if (presented_ == 1) {
        update(); // first presented frame done: schedule a Qt paint so external PrintWindow sees a painted tree
    }
    if (targetFrames_ > 0 && presented_ >= targetFrames_) {
        qApp->quit();
    }
}

void StudioViewport::shutdownRenderers() {
    stop();
    if (gl_ != nullptr) {
        gl_->setPreSwapHook(nullptr); // clear the hook before teardown deletes this viewport (GL shutdown also clears it)
    }
#if ROBLOX_STUDIO_VULKAN
    if (backend_ == BackendVulkan) {
        vulkan_.shutdown(); // surface dies while the child HWND still lives
    }
#endif
#if defined(STUDIO_GL_OVERLAY)
    if (overlayProgram_ != 0) { // delete our objects while the context is still current (before gl_ teardown)
        glDeleteProgram(overlayProgram_);
        overlayProgram_ = 0;
    }
    if (overlayVao_ != 0) {
        glDeleteVertexArrays(1, &overlayVao_);
        overlayVao_ = 0;
    }
    if (overlayVbo_ != 0) {
        glDeleteBuffers(1, &overlayVbo_);
        overlayVbo_ = 0;
    }
#endif
    selectedInstance_ = nullptr; // borrowed selection never outlives renderer teardown
    if (gl_ != nullptr) {
        gl_->shutdown();
        delete gl_;
        gl_ = nullptr;
    }
    backend_ = BackendNone;
    scenePresent_ = false;
    if (childWindow_.isValid()) {
        childWindow_.destroy();
    }
}
