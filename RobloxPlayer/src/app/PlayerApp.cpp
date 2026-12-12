// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PlayerApp.cpp - PlayerApp implementation: parse, place/scripts boot, present loop, verdicts.
//
//	TODOS: script events/lifecycle, character animation/collision; test modes Debug-only.
// ================================
#include "app/PlayerApp.h"

#define NOMINMAX
#include <windows.h>
#include "RobloxPlatform/platform/Window.h"
#include "RobloxPlatform/renderer/vulkan/VulkanRenderer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using RobloxPlatform::Assets::AssetResolver;
using RobloxPlatform::Platform::InputEvent;
using RobloxPlatform::Platform::InputEventType;
using RobloxPlatform::Platform::KeyCode;
using RobloxPlatform::Platform::MouseButton;
using RobloxPlatform::Platform::Window;
using RobloxPlatform::Platform::WindowDesc;
using RobloxPlatform::Platform::WindowKind;
using RobloxPlatform::Renderer::ClearColor;
using RobloxPlatform::Renderer::VulkanRenderer;
using RobloxPlatform::Runtime::Instance;
using RobloxPlatform::Runtime::Workspace;

constexpr const char* kWindowTitle = "RobloxPlayer (skeleton)";
constexpr std::int32_t kWindowWidth = 800;
constexpr std::int32_t kWindowHeight = 600;
#ifdef ROBLOX_TEST_MODES
constexpr int kSelftestFrames = 10;
#endif
constexpr int kNormalMaxFrames = 300;

constexpr float kCubeStartAngleY = 0.785398185f; // 45deg, Vera wave-4 proof angle
constexpr float kCubeAngleStep = 0.01f; // cube rotation, rad/frame
#ifdef ROBLOX_TEST_MODES
constexpr int kOrbitTestFrames = 2; // --orbit-test presented frames
constexpr int kCharacterTestSteps = 120; // --character-test simulated steps at dt=1/60
constexpr int kCharacterTestJumpStep = 60; // scripted Space jump step in --character-test
#endif

// Usage text / argument parsing.

void printUsage(std::FILE* out) {
    std::fprintf(out,
                 "Usage: RobloxPlayer [options]\n"
                 "  --content <dir>     Content root (repeatable, first wins).\n"
                 "                      Explicit roots replace the defaults below.\n"
                 "  --localplace <file> Local .rbxl place to load; failed loads fall back\n"
                 "                      to cube/clear, loaded places use scene when its .spv resolves.\n"
                 "  --luau <file>       Luau script run after place load with game bindings.\n"
#ifdef ROBLOX_TEST_MODES
                 "  --selftest          Hidden-window smoke test: present 10 frames,\n"
                 "                      scene line if loaded place + scene .spv resolve,\n"
                 "                      else cube if cube .spv resolves (else clear line), exit 0.\n"
                                  "  --orbit-test        Hidden 2-frame scene check: synthetic drag+wheel+W\n"
                 "                      fly through the input handler/stepCamera, exit 0.\n"
                  "  --selftest-scripts  Hidden synthetic check: in-code Lighting+Script\n"
                  "                      place, place scripts + lighting sky, clear readback.\n"
#endif
                 "  --character         Spawn the block character (Part children of Workspace);\n"
                 "                      WASD moves it relative camera yaw, Space jumps, camera follows.\n"
                 "  --coregui           CoreGui HUD on (default; health/hotbar/backpack over the viewport).\n"
                 "  --no-coregui        CoreGui HUD off (no coregui.sui load, no per-frame HUD paint).\n"
#ifdef ROBLOX_TEST_MODES
                 "  --character-test    Headless: spawn over --localplace (or synthetic ground),\n"
                 "                      120 steps dt=1/60 with a scripted jump, print rest y, exit.\n"
                 "  --show              Show the window (normal mode only; ignored\n"
                 "                      with --selftest/--orbit-test). Default: hidden.\n"
#else
                 "  --show              Show the window (normal mode only). Default: hidden.\n"
#endif
                 "  --help              Print this usage and exit 0.\n"
                 "Unknown options or missing values: usage here, exit 2.\n"
                 "Defaults (only with no --content, existing dirs only):\n"
                 "  <exeDir>/content\n"
                 "  <exeDir>/../content/shared\n"
                 "  <exeDir>/../content/player\n");
    std::fflush(out);
}

// Sequential parse; false on usage error, --help stops parse.
bool parseOptions(int argc, char* argv[], Options& opts) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i] != nullptr ? argv[i] : "";
        if (arg == "--help") {
            opts.help = true;
            return true;
        }
#ifdef ROBLOX_TEST_MODES
        if (arg == "--selftest") {
            opts.selftest = true;
            continue;
        }
        if (arg == "--orbit-test") {
            opts.orbitTest = true;
            continue;
        }
        if (arg == "--selftest-scripts") {
            opts.selftestScripts = true;
            continue;
        }
#endif
        if (arg == "--character") {
            opts.character = true;
            continue;
        }
        if (arg == "--coregui") {
            opts.coreGui = true;
            opts.coreGuiExplicit = true;
            continue;
        }
        if (arg == "--no-coregui") {
            opts.coreGui = false;
            continue;
        }
#ifdef ROBLOX_TEST_MODES
        if (arg == "--character-test") {
            opts.characterTest = true;
            continue;
        }
#endif
        if (arg == "--show") {
            opts.show = true;
            continue;
        }
        if (arg == "--content") {
            if (i + 1 >= argc || argv[i + 1] == nullptr || argv[i + 1][0] == '\0') {
                return false;
            }
            opts.contentRoots.emplace_back(argv[++i]);
            continue;
        }
        if (arg == "--localplace") {
            if (i + 1 >= argc || argv[i + 1] == nullptr || argv[i + 1][0] == '\0') {
                return false;
            }
            opts.localPlace = fs::path(argv[++i]);
            opts.hasLocalPlace = true; // repeated flag: last one wins
            continue;
        }
        if (arg == "--luau") {
            if (i + 1 >= argc || argv[i + 1] == nullptr || argv[i + 1][0] == '\0') {
                return false;
            }
            opts.luauScript = fs::path(argv[++i]);
            opts.hasLuau = true; // repeated flag: last one wins
            continue;
        }
        const std::string contentPrefix = "--content=";
        if (arg.compare(0, contentPrefix.size(), contentPrefix) == 0) {
            const std::string value = arg.substr(contentPrefix.size());
            if (value.empty()) {
                return false;
            }
            opts.contentRoots.emplace_back(value);
            continue;
        }
        const std::string localPlacePrefix = "--localplace=";
        if (arg.compare(0, localPlacePrefix.size(), localPlacePrefix) == 0) {
            const std::string value = arg.substr(localPlacePrefix.size());
            if (value.empty()) {
                return false;
            }
            opts.localPlace = fs::path(value);
            opts.hasLocalPlace = true; // repeated flag: last one wins
            continue;
        }
        const std::string luauPrefix = "--luau=";
        if (arg.compare(0, luauPrefix.size(), luauPrefix) == 0) {
            const std::string value = arg.substr(luauPrefix.size());
            if (value.empty()) {
                return false;
            }
            opts.luauScript = fs::path(value);
            opts.hasLuau = true; // repeated flag: last one wins
            continue;
        }
        return false; // unknown argument (including positionals)
    }
    return true;
}

// Default content roots (existing only); exeDir from argv[0].
fs::path exeDirFromArgv0(const char* argv0) {
    std::error_code ec;
    fs::path exeDir;
    if (argv0 != nullptr && argv0[0] != '\0') {
        exeDir = fs::path(argv0).parent_path();
    }
    if (exeDir.empty()) {
        exeDir = fs::current_path(ec);
        return exeDir;
    }
    const fs::path absoluteDir = fs::absolute(exeDir, ec);
    return ec ? exeDir : absoluteDir;
}

// Task-specified default candidates, kept only when present on disk.
std::vector<fs::path> defaultContentRoots(const fs::path& exeDir) {
    const fs::path candidates[] = {
        exeDir / "content",
        exeDir / ".." / "content" / "shared",
        exeDir / ".." / "content" / "player",
    };
    std::vector<fs::path> roots;
    for (const fs::path& candidate : candidates) {
        std::error_code ec;
        if (fs::is_directory(candidate, ec)) {
            roots.push_back(candidate);
        }
    }
    return roots;
}

bool isDirectory(const fs::path& path) {
    std::error_code ec;
    return fs::is_directory(path, ec);
}

} // namespace

// Thin wrapper: Core owns the timestamped line; the [player] tag stays caller-side here.
void logPlayer(const std::string& message) {
    RobloxPlatform::Core::logLine("player", message);
}

PlayerApp::PlayerApp(int argc, char* argv[])
    : argc_(argc), argv_(argv), placeSession_(app_) {
}

int PlayerApp::run() {
    if (!parseOptions(argc_, argv_, opts_)) {
        printUsage(stderr);
        return 2;
    }
    if (opts_.help) {
        printUsage(stdout);
        return 0;
    }

#ifdef ROBLOX_TEST_MODES
    const bool wantVisible = opts_.show && !opts_.selftest && !opts_.orbitTest && !opts_.selftestScripts && !opts_.characterTest; // hidden in test modes (no focus steal)
#else
    const bool wantVisible = opts_.show; // Release: --show only, no hidden test modes
#endif
    // AssetResolver configuration.
    const fs::path exeDir = exeDirFromArgv0(argc_ > 0 ? argv_[0] : nullptr);
    const bool explicitRoots = !opts_.contentRoots.empty();
    const std::vector<fs::path> roots =
        explicitRoots ? opts_.contentRoots : defaultContentRoots(exeDir);

    resolver_.configure(roots);
    const std::vector<fs::path>& configuredRoots = resolver_.contentRoots();

    std::size_t resolvedCount = 0;
    for (const fs::path& root : configuredRoots) {
        if (isDirectory(root)) {
            ++resolvedCount;
        }
    }

    const char* modeName = "normal";
#ifdef ROBLOX_TEST_MODES
    modeName = opts_.characterTest ? "character-test" : (opts_.orbitTest ? "orbit-test" : (opts_.selftestScripts ? "selftest-scripts" : (opts_.selftest ? "selftest" : "normal")));
#endif
    logPlayer(formatString(
        "config content_roots=%zu resolved=%zu localplace=%s mode=%s show=%s",
        configuredRoots.size(), resolvedCount,
        opts_.hasLocalPlace ? opts_.localPlace.string().c_str() : "<offline-none>",
        modeName,
        wantVisible ? "true" : "false"));
    if (!explicitRoots) {
        logPlayer(formatString("content roots source=default exeDir=%s",
                               exeDir.string().c_str()));
    } else {
        logPlayer("content roots source=explicit(--content)");
    }
    for (std::size_t i = 0; i < configuredRoots.size(); ++i) {
        logPlayer(formatString("content root[%zu]=%s (%s)", i,
                               configuredRoots[i].string().c_str(),
                               isDirectory(configuredRoots[i]) ? "exists"
                                                                : "missing"));
    }
    if (opts_.hasLocalPlace) {
        std::error_code ec;
        const bool exists = fs::is_regular_file(opts_.localPlace, ec);
        logPlayer(formatString("localplace exists=%s", exists ? "true" : "false"));
    }

#ifdef ROBLOX_TEST_MODES
    if (opts_.selftestScripts) {
        placeSession_.buildSelftestScriptsPlace();
    } else
#endif
    if (opts_.hasLocalPlace) {
        placeSession_.loadPlace(opts_.localPlace);
    }

#ifdef ROBLOX_TEST_MODES
    if (opts_.characterTest) { // headless: pure Character::step sim, no window/present loop involved (scene loop untouched)
        Instance* testWorkspace = app_.dataModel != nullptr ? app_.dataModel->findFirstChildOfClass("Workspace") : nullptr;
        if (!character_.buildCharacter(testWorkspace)) { // null workspace inside builds the synthetic ground place
            logPlayer("character build failed");
            return 1;
        }
        const std::size_t testWorkspaceParts = character_.workspace() != nullptr ? character_.workspace()->parts().size() : std::size_t{0};
        logPlayer(formatString("character spawned parts=%zu charParts=%zu", testWorkspaceParts, character_.partCount()));
        for (int stepIndex = 0; stepIndex < kCharacterTestSteps; ++stepIndex) {
            if (stepIndex == kCharacterTestJumpStep) {
                InputEvent jumpDown{};
                jumpDown.type = InputEventType::KeyDown;
                jumpDown.key = KeyCode::Space;
                character_.applyInputEvent(jumpDown); // same input API as live --character play
                character_.step(1.0f / 60.0f, 0.0f);
                InputEvent jumpUp{};
                jumpUp.type = InputEventType::KeyUp;
                jumpUp.key = KeyCode::Space;
                character_.applyInputEvent(jumpUp);
            } else {
                character_.step(1.0f / 60.0f, 0.0f);
            }
        }
        const auto restOrigin = character_.origin();
        logPlayer(formatString("character-test y=%.3f jumps=%d grounded=%d", static_cast<double>(restOrigin.y), character_.jumps(), character_.grounded() ? 1 : 0));
        return (character_.grounded() && character_.jumps() == 1) ? 0 : 1; // 0 on the landed-after-one-jump path
    }
#endif

    float skyClearC[4] = {0.45f, 0.65f, 0.9f, 1.0f}; // default 2016 sky until Lighting prop overrides
    ClearColor skyClear{0.45f, 0.65f, 0.9f, 1.0f};
    placeSession_.resolveLightingSky(skyClearC, skyClear);
    std::vector<Instance*> placeScripts;
    placeSession_.collectPlaceScripts(placeScripts);

    if (placeSession_.runScriptsAndLuau(placeScripts, opts_.hasLuau, opts_.luauScript) != 0) {
        return 1;
    }

    if (opts_.character) { // live mode (default off): spawn after scripts so the world is final; --character-test returned above
        Instance* liveWorkspace = app_.dataModel != nullptr ? app_.dataModel->findFirstChildOfClass("Workspace") : nullptr;
        if (!character_.buildCharacter(liveWorkspace)) {
            logPlayer("character build failed");
            return 1;
        }
        const std::size_t liveWorkspaceParts = character_.workspace() != nullptr ? character_.workspace()->parts().size() : std::size_t{0};
        logPlayer(formatString("character spawned parts=%zu charParts=%zu", liveWorkspaceParts, character_.partCount()));
    }

    // Hidden (or --show) window; Vulkan present loop below.
    WindowDesc desc;
    desc.kind = WindowKind::TopLevel;
    desc.title = kWindowTitle;
    desc.width = kWindowWidth;
    desc.height = kWindowHeight;
    desc.visible = wantVisible; // false = created hidden (no focus steal)

    Window window;
    window.setInputCallback([this](const InputEvent& event) {
        camera_.applyInputEvent(event); // mouse/resize/close always reach the camera handler
        if (opts_.character) {
            character_.applyInputEvent(event); // character mode: WASD/Space also tracked for the character step below
        }
    });
    if (!window.create(desc)) {
        logPlayer("window create failed");
        return 1;
    }
    camera_.clearPendingResizes(); // initial Resize from create(): swapchain below reads current client rect
    camera_.resetDragState();
    if (wantVisible && !window.isVisible()) {
        window.show();
    }
    logPlayer(formatString(
        "window created title=\"%s\" size=%dx%d visible=%s handle=%p",
        kWindowTitle, static_cast<int>(kWindowWidth),
        static_cast<int>(kWindowHeight), window.isVisible() ? "true" : "false",
        window.nativeHandle()));

    if (opts_.coreGui) { // CoreGui HUD default ON v1; staged coregui.sui missing = non-fatal no-HUD (see pia.md wave-16)
        std::string coreGuiError;
        if (coreGui_.load(resolver_, coreGuiError)) {
            logPlayer(formatString("coregui loaded backend=%s health=%d", coreGui_.backendTag().c_str(), coreGui_.health()));
        } else {
            logPlayer(formatString("coregui unavailable (%s) - no HUD", coreGuiError.c_str()));
        }
    }

    VulkanRenderer renderer;
    VkResult vulkanResult = renderer.createInstance();
    if (vulkanResult != VK_SUCCESS) {
        logPlayer(formatString("vulkan unavailable stage=createInstance result=%d",
                               static_cast<int>(vulkanResult)));
        renderer.shutdown();
        window.destroy();
        return 1;
    }
    vulkanResult = renderer.createDevice();
    if (vulkanResult != VK_SUCCESS) {
        logPlayer(formatString("vulkan unavailable stage=createDevice result=%d",
                               static_cast<int>(vulkanResult)));
        renderer.shutdown();
        window.destroy();
        return 1;
    }
    vulkanResult = renderer.createSurface(window.nativeHandle());
    if (vulkanResult != VK_SUCCESS) {
        logPlayer(formatString("vulkan unavailable stage=createSurface result=%d",
                               static_cast<int>(vulkanResult)));
        renderer.shutdown();
        window.destroy();
        return 1;
    }
    vulkanResult = renderer.createSwapchain();
    if (vulkanResult != VK_SUCCESS) {
        logPlayer(formatString("vulkan unavailable stage=createSwapchain result=%d",
                               static_cast<int>(vulkanResult)));
        renderer.shutdown();
        window.destroy();
        return 1;
    }
    logPlayer(formatString(
        "vulkan swapchain extent=%ux%u format=%d presentCapable=%s",
        renderer.swapchainExtent().width, renderer.swapchainExtent().height,
        static_cast<int>(renderer.swapchainFormat()),
        renderer.isPresentCapable() ? "true" : "false"));

    // Scene present when a place loaded and both scene .spv resolve; else cube/clear below.
    Workspace* sceneWorkspace = nullptr;
    if (app_.dataModel) {
        sceneWorkspace = static_cast<Workspace*>(
            app_.dataModel->findFirstChildOfClass("Workspace"));
    }
    std::string sceneVertexSpv;
    std::string sceneFragmentSpv;
    std::string cubeVertexSpv;
    std::string cubeFragmentSpv;
    bool scenePresent = false;
    if (sceneWorkspace != nullptr
#ifdef ROBLOX_TEST_MODES
        && !opts_.selftestScripts
#endif
    ) {
        const auto sceneVsPath = resolver_.resolve("shaders/scene_vs.spv");
        const auto scenePsPath = resolver_.resolve("shaders/scene_ps.spv");
        if (sceneVsPath.has_value() && scenePsPath.has_value()) {
            sceneVertexSpv = sceneVsPath->string();
            sceneFragmentSpv = scenePsPath->string();
            vulkanResult = renderer.createScenePresentPipeline(
                sceneVertexSpv.c_str(), sceneFragmentSpv.c_str());
            if (vulkanResult != VK_SUCCESS) {
                logPlayer(formatString(
                    "vulkan unavailable stage=createScenePresentPipeline result=%d",
                    static_cast<int>(vulkanResult)));
                renderer.shutdown();
                window.destroy();
                return 1;
            }
            scenePresent = true;
            logPlayer(formatString("vulkan scene pipeline vs=%s ps=%s",
                                   sceneVertexSpv.c_str(), sceneFragmentSpv.c_str()));
        } else {
            logPlayer("vulkan scene unavailable (spv missing) - cube/clear loop");
        }
    }

    // Cube present when both .spv resolve via the member resolver; else clear loop.
    bool cubePresent = false;
    if (!scenePresent
#ifdef ROBLOX_TEST_MODES
        && !opts_.selftestScripts // synthetic mode: clear-only readback proof
#endif
    ) {
        const auto cubeVsPath = resolver_.resolve("shaders/cube_vs.spv");
        const auto cubePsPath = resolver_.resolve("shaders/cube_ps.spv");
        if (cubeVsPath.has_value() && cubePsPath.has_value()) {
            cubeVertexSpv = cubeVsPath->string();
            cubeFragmentSpv = cubePsPath->string();
            vulkanResult = renderer.createCubePresentPipeline(
                cubeVertexSpv.c_str(), cubeFragmentSpv.c_str());
            if (vulkanResult != VK_SUCCESS) {
                logPlayer(formatString(
                    "vulkan unavailable stage=createCubePresentPipeline result=%d",
                    static_cast<int>(vulkanResult)));
                renderer.shutdown();
                window.destroy();
                return 1;
            }
            cubePresent = true;
            logPlayer(formatString("vulkan cube pipeline vs=%s ps=%s",
                                   cubeVertexSpv.c_str(), cubeFragmentSpv.c_str()));
        } else {
            logPlayer("vulkan cube unavailable (spv missing) - clear loop");
        }
    }


#ifdef ROBLOX_TEST_MODES
    if (opts_.orbitTest) { // synthetic events via applyInputEvent, same handler as real pointer input
        InputEvent down{};
        down.type = InputEventType::MouseButtonDown;
        down.button = MouseButton::Left;
        down.mouseX = 100;
        down.mouseY = 100;
        camera_.applyInputEvent(down);
        InputEvent move1{};
        move1.type = InputEventType::MouseMove;
        move1.mouseX = 220;
        move1.mouseY = 160;
        camera_.applyInputEvent(move1);
        InputEvent move2{};
        move2.type = InputEventType::MouseMove;
        move2.mouseX = 260;
        move2.mouseY = 180;
        camera_.applyInputEvent(move2);
        InputEvent up{};
        up.type = InputEventType::MouseButtonUp;
        up.button = MouseButton::Left;
        up.mouseX = 260;
        up.mouseY = 180;
        camera_.applyInputEvent(up);
        InputEvent wheel{};
        wheel.type = InputEventType::MouseWheel;
        wheel.wheelDelta = -120;
        camera_.applyInputEvent(wheel);
        InputEvent resize{};
        resize.type = InputEventType::Resize;
        resize.width = 1024;
        resize.height = 768;
        camera_.applyInputEvent(resize);
        InputEvent keyDown{};
        keyDown.type = InputEventType::KeyDown;
        keyDown.key = KeyCode::W;
        camera_.applyInputEvent(keyDown);
        for (int i = 0; i < 30; ++i) {
            camera_.stepCamera(renderer, 1.0f / 60.0f);
        }
        InputEvent keyUp{};
        keyUp.type = InputEventType::KeyUp;
        keyUp.key = KeyCode::W;
        camera_.applyInputEvent(keyUp);
    }

#endif

#ifdef ROBLOX_TEST_MODES
    const int targetFrames = opts_.orbitTest ? kOrbitTestFrames : ((opts_.selftest || opts_.selftestScripts) ? kSelftestFrames : kNormalMaxFrames);
#else
    const int targetFrames = kNormalMaxFrames; // Release: no test-mode frame caps
#endif
    int presented = 0;
    bool coreGuiProofPrinted = false; // frame-5 healthPx proof prints once (selftest only, armed in the success branch)
    [[maybe_unused]] bool coreGuiProofFailed = false; // read only by the Debug selftest verdict
    [[maybe_unused]] bool quit = false; // read only by Debug test verdicts
    bool vulkanFailed = false;
    VkResult lastResult = VK_SUCCESS;
    std::uint32_t lastReadbackAvg = 0;
    float cubeAngleY = kCubeStartAngleY; // first cube frame: 45deg, then +0.01 rad/frame
    std::uint8_t cubeFirstCenter[4] = {0, 0, 0, 0}; // frame-0 centre at 45deg (Vera-proof deterministic)
    bool cubeCenterCaptured = false;
    std::uint8_t sceneFirstCenter[4] = {0, 0, 0, 0}; // frame-0 centre (presented==0 only; later frames pass nullptr)
    bool sceneCenterCaptured = false;
    const auto loopStart = std::chrono::steady_clock::now();
    auto lastFrameTime = loopStart;
    std::pair<int, int> lastResizeSize{0, 0}; // last recreated size; duplicates skipped
    int consecutiveOutOfDate = 0;
    while (presented < targetFrames) {
        if (!window.processEvents()) {
            quit = true; // backend quit posted (e.g. after WM_DESTROY)
            break;
        }
        for (const auto& pendingSize : camera_.pendingResizes()) {
            if (pendingSize.first <= 0 || pendingSize.second <= 0 || pendingSize == lastResizeSize) {
                continue;
            }
            lastResizeSize = pendingSize;
            const VkResult resizeResult = renderer.recreateSwapchain(static_cast<std::uint32_t>(pendingSize.first), static_cast<std::uint32_t>(pendingSize.second)); // failure: logged, loop falls through to render/OOD retry
            logPlayer(formatString("resize %dx%d recreated result=%d", pendingSize.first, pendingSize.second, static_cast<int>(resizeResult)));
        }
        camera_.clearPendingResizes();
        if (camera_.closeRequested()) {
            break;
        }
        const auto frameNow = std::chrono::steady_clock::now();
        const float frameDt = static_cast<float>(std::chrono::duration<double>(frameNow - lastFrameTime).count());
        lastFrameTime = frameNow;
        if (opts_.character) {
            character_.step(frameDt, camera_.orbit().azimuth); // --character: WASD/Space move the character, not the fly target
        }
        if (scenePresent) {
            if (opts_.character) { // camera target follows the character centre; orbit eye offset preserved
                float orbitOff[3] = {0.0f, 0.0f, 0.0f};
                camera_.orbitOffset(orbitOff);
                const auto charOrigin = character_.origin();
                const float followTarget[3] = {charOrigin.x, charOrigin.y, charOrigin.z};
                const float followEye[3] = {charOrigin.x + orbitOff[0], charOrigin.y + orbitOff[1], charOrigin.z + orbitOff[2]};
                renderer.setSceneCamera(followEye, followTarget, 60.0f); // 60deg: PlayerCamera orbit fov
            } else {
                camera_.stepCamera(renderer, frameDt); // scene-only fly/orbit camera, every frame (dt clamped inside)
            }
            std::uint8_t centerOut[4] = {0, 0, 0, 0};
            lastResult = renderer.renderSceneFrame(sceneWorkspace, skyClearC, presented == 0 ? centerOut : nullptr);
            if ((lastResult == VK_SUCCESS || lastResult == VK_SUBOPTIMAL_KHR) && presented == 0 && !sceneCenterCaptured) {
                for (int c = 0; c < 4; ++c) {
                    sceneFirstCenter[c] = centerOut[c];
                }
                sceneCenterCaptured = true;
            }
        } else if (cubePresent) {
            std::uint8_t centerOut[4] = {0, 0, 0, 0};
            lastResult = renderer.renderCubeFrame(skyClearC, cubeAngleY, presented == 0 ? centerOut : nullptr);
            if ((lastResult == VK_SUCCESS || lastResult == VK_SUBOPTIMAL_KHR) && presented == 0 && !cubeCenterCaptured) {
                for (int c = 0; c < 4; ++c) {
                    cubeFirstCenter[c] = centerOut[c];
                }
                cubeCenterCaptured = true;
            }
        } else {
            std::uint32_t frame0ReadbackAvg = 0;
            lastResult = renderer.renderClearFrame(skyClear, presented == 0 ? &frame0ReadbackAvg : nullptr);
            if ((lastResult == VK_SUCCESS || lastResult == VK_SUBOPTIMAL_KHR) && presented == 0) {
                lastReadbackAvg = frame0ReadbackAvg;
            }
        }
        if (lastResult == VK_ERROR_OUT_OF_DATE_KHR) { // OOD safety net only; Resize path above uses recreateSwapchain(w,h)
            if (consecutiveOutOfDate == 0) {
                logPlayer("swapchain out of date - recreating");
            }
            ++consecutiveOutOfDate;
            VkResult recreateResult = renderer.recreateSwapchain(0, 0); // 0x0 = client rect; stored .spv paths lazy-rebuild pipelines next frame
            if (recreateResult != VK_SUCCESS && recreateResult != VK_SUBOPTIMAL_KHR) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1)); // zero extent/minimized: keep pumping events, retry next frame
                continue;
            }
            if (consecutiveOutOfDate > 60) {
                vulkanFailed = true;
                break;
            }
            continue; // next render*Frame presents on the recreated swapchain/pipeline
        }
        if (lastResult == VK_SUCCESS || lastResult == VK_SUBOPTIMAL_KHR) {
            consecutiveOutOfDate = 0;
            if (cubePresent) {
                cubeAngleY += kCubeAngleStep; // rotate +0.01 rad/frame after each presented cube frame
            }
            ++presented;
            if (opts_.coreGui && coreGui_.isLoaded()) { // HUD after present: GDI BitBlt over the Vulkan window (flicker compositing risk logged in pia.md)
                const HWND windowHandle = static_cast<HWND>(window.nativeHandle());
                RECT clientRect{};
                if (windowHandle != nullptr && GetClientRect(windowHandle, &clientRect) && clientRect.right > clientRect.left && clientRect.bottom > clientRect.top) {
                    HDC windowDc = GetDC(windowHandle);
                    if (windowDc != nullptr) {
                        coreGui_.paint(windowDc, static_cast<int>(clientRect.right - clientRect.left), static_cast<int>(clientRect.bottom - clientRect.top));
                        ReleaseDC(windowHandle, windowDc);
                    }
                }
            }
#ifdef ROBLOX_TEST_MODES
            if (opts_.selftest && !coreGuiProofPrinted && presented >= 5 && opts_.coreGui && (coreGui_.isLoaded() || opts_.coreGuiExplicit)) { // proof counts pixels on a private memory DC, never the window
                coreGuiProofPrinted = true;
                const int healthPx = coreGui_.countHealthPixels(static_cast<int>(renderer.swapchainExtent().width), static_cast<int>(renderer.swapchainExtent().height));
                coreGuiProofFailed = healthPx <= 0;
                logPlayer(formatString("coregui healthPx=%d result=%s", healthPx, healthPx > 0 ? "ok" : "fail"));
            }
#endif
        } else {
            vulkanFailed = true;
            break;
        }
    }

#ifdef ROBLOX_TEST_MODES
    const double loopAvgMs = presented > 0 ? std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - loopStart).count() / static_cast<double>(presented) : 0.0;
#endif
    renderer.shutdown(); // surface dies while HWND still lives
    window.destroy();

    if (scenePresent) {
        logPlayer(formatString(
            "vulkan scene present=%d/%d center=%u,%u,%u,%u result=%d", presented,
            targetFrames, static_cast<unsigned>(sceneFirstCenter[0]),
            static_cast<unsigned>(sceneFirstCenter[1]),
            static_cast<unsigned>(sceneFirstCenter[2]),
            static_cast<unsigned>(sceneFirstCenter[3]),
            static_cast<int>(lastResult)));
    } else if (cubePresent) {
        logPlayer(formatString(
            "vulkan cube present=%d/%d center=%u,%u,%u,%u result=%d", presented,
            targetFrames, static_cast<unsigned>(cubeFirstCenter[0]),
            static_cast<unsigned>(cubeFirstCenter[1]),
            static_cast<unsigned>(cubeFirstCenter[2]),
            static_cast<unsigned>(cubeFirstCenter[3]),
            static_cast<int>(lastResult)));
    } else {
        logPlayer(formatString("vulkan present=%d/%d result=%d", presented,
                               targetFrames, static_cast<int>(lastResult)));
        logPlayer(formatString("vulkan readbackAvg=%u", lastReadbackAvg));
    }

#ifdef ROBLOX_TEST_MODES
    if (opts_.orbitTest) {
        float storedEye[3] = {0.0f, 0.0f, 0.0f};
        float storedTarget[3] = {0.0f, 0.0f, 0.0f};
        float storedFov = 0.0f;
        renderer.getSceneCamera(storedEye, storedTarget, &storedFov);
        float computedEye[3] = {0.0f, 0.0f, 0.0f};
        camera_.eye(computedEye);
        const float* printEye = scenePresent ? storedEye : computedEye;
        const float* printTarget = scenePresent ? storedTarget : camera_.target();
        const std::uint8_t* printCenter = scenePresent ? sceneFirstCenter : (cubePresent ? cubeFirstCenter : sceneFirstCenter);
        logPlayer(formatString(
            "orbit-test eye=%.3f,%.3f,%.3f target=%.3f,%.3f,%.3f center=%u,%u,%u,%u",
            static_cast<double>(printEye[0]), static_cast<double>(printEye[1]),
            static_cast<double>(printEye[2]), static_cast<double>(printTarget[0]),
            static_cast<double>(printTarget[1]), static_cast<double>(printTarget[2]),
            static_cast<unsigned>(printCenter[0]),
            static_cast<unsigned>(printCenter[1]), static_cast<unsigned>(printCenter[2]),
            static_cast<unsigned>(printCenter[3])));
        logPlayer(formatString("loop avgMs=%.3f", loopAvgMs));
        const float targetLenSq = camera_.target()[0] * camera_.target()[0] + camera_.target()[1] * camera_.target()[1] + camera_.target()[2] * camera_.target()[2];
        if (presented == kOrbitTestFrames && !quit && !camera_.closeRequested() && !vulkanFailed && targetLenSq > 1.0f) {
            return 0;
        }
        logPlayer(formatString(
            "orbit-test failed frames=%d quit=%s close=%s vulkan=%s", presented,
            quit ? "true" : "false", camera_.closeRequested() ? "true" : "false",
            vulkanFailed ? "true" : "false"));
        return 1;
    }
#endif

#ifdef ROBLOX_TEST_MODES
    if (opts_.selftest || opts_.selftestScripts) {
        logPlayer(formatString("loop avgMs=%.3f", loopAvgMs));
        bool selftestOk = presented == kSelftestFrames && !quit && !camera_.closeRequested() && !vulkanFailed && !coreGuiProofFailed;
        if (opts_.selftestScripts) { // frame0 clear avg must equal the Lighting sky bytes avg (alpha 255)
            const auto skyByte = [](float v) { return static_cast<unsigned>(std::floor(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f)); };
            const unsigned expectedAvg = (skyByte(skyClearC[0]) + skyByte(skyClearC[1]) + skyByte(skyClearC[2]) + 255u) / 4u;
            logPlayer(formatString("selftest-scripts readbackAvg=%u expected=%u", lastReadbackAvg, expectedAvg));
            selftestOk = selftestOk && lastReadbackAvg == expectedAvg;
        }
        if (selftestOk) {
            logPlayer("selftest ok frames=10");
            return 0;
        }
        logPlayer(formatString(
            "selftest failed frames=%d quit=%s close=%s vulkan=%s", presented,
            quit ? "true" : "false", camera_.closeRequested() ? "true" : "false",
            vulkanFailed ? "true" : "false"));
        return 1;
    }
#endif

    if (vulkanFailed) {
        logPlayer(formatString("shutdown failed frames=%d", presented));
        return 1;
    }

    logPlayer(formatString("shutdown clean frames=%d", presented));
    return 0;
}
