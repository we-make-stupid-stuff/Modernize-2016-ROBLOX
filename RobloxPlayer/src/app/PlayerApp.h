// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PlayerApp.h - Player app state, args, resolver config, window + present loop, test modes.
//
//	TODOS: script events/lifecycle, character animation/collision; test modes Debug-only.
// ================================
#pragma once

#include "place/PlaceSession.h"
#include "camera/PlayerCamera.h"
#include "gui/CoreGui.h"
#include "RobloxPlatform/runtime/Character.h"

#include "RobloxPlatform/assets/AssetResolver.h"
#include "RobloxPlatform/core/Log.h"
#include "RobloxPlatform/runtime/DataModel.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

struct Options {
    std::vector<std::filesystem::path> contentRoots; // explicit --content, order = priority
    std::filesystem::path localPlace;
    bool hasLocalPlace = false;
    std::filesystem::path luauScript;
    bool hasLuau = false;
#ifdef ROBLOX_TEST_MODES
    bool selftest = false;
#endif
    bool show = false;
#ifdef ROBLOX_TEST_MODES
    bool orbitTest = false;
    bool selftestScripts = false;
#endif
    bool character = false; // --character: WASD/Space drive the character (default off)
    bool coreGui = true; // CoreGui HUD: ON by default v1 (all configurations); --no-coregui disables, --coregui explicit on
    bool coreGuiExplicit = false; // --coregui passed explicitly (selftest frame-5 proof gates on this when the doc is unstaged)
#ifdef ROBLOX_TEST_MODES
    bool characterTest = false; // --character-test: headless 120-step sim, no window
#endif
    bool help = false;
};

// AppState lives in PlayerApp scope so a loaded place outlives the present loop.
struct AppState {
    RobloxPlatform::Runtime::InstancePtr dataModel; // loaded place root; null when none/failed
};

// Thin wrapper over Core logging with the caller-side "player" tag; shared by the Player TUs.
void logPlayer(const std::string& message);

using RobloxPlatform::Core::formatString; // Core printf-style formatting, shared by the Player TUs

class PlayerApp {
public:
    PlayerApp(int argc, char* argv[]);

    // Full shell run: arg parse, place/scripts, window, present loop, verdicts; returns the process exit code.
    int run();

private:
    int argc_;
    char** argv_;
    Options opts_;
    RobloxPlatform::Assets::AssetResolver resolver_;
    AppState app_;
    PlaceSession placeSession_;
    PlayerCamera camera_;
    CoreGui coreGui_;
    RobloxPlatform::Runtime::Character character_; // destroyed first; parts are owned by app_/synthetic workspace, pointers only here
};
