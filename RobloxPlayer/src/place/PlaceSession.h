// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PlaceSession.h - Place load, Lighting sky, place scripts + --luau VM block, synthetic place.
//
//	TODOS: script events/lifecycle; synthetic builder Debug-only.
// ================================
#pragma once

#include "RobloxPlatform/runtime/DataModel.h"

#include <filesystem>
#include <vector>

struct AppState;

namespace RobloxPlatform {
namespace Renderer {
struct ClearColor;
} // namespace Renderer
} // namespace RobloxPlatform

class PlaceSession {
public:
    explicit PlaceSession(AppState& app);

    // Load --localplace into AppState (logs loaded/failed; dataModel stays null on failure).
    void loadPlace(const std::filesystem::path& path);

#ifdef ROBLOX_TEST_MODES
    // Build the synthetic --selftest-scripts place (logs the built line).
    void buildSelftestScriptsPlace();
#endif

    // Lighting BackgroundColor (else Color) -> sky arrays when present (logs the lighting sky line).
    void resolveLightingSky(float skyClearC[4], RobloxPlatform::Renderer::ClearColor& skyClear);

    // Collect Script/LocalScript descendants with a non-empty string Source, document order.
    void collectPlaceScripts(std::vector<RobloxPlatform::Runtime::Instance*>& out) const;

    // Run place scripts then the --luau file on ONE VM (bare root scoped); 1 = fatal VM create, caller exits 1.
    int runScriptsAndLuau(const std::vector<RobloxPlatform::Runtime::Instance*>& placeScripts, bool hasLuau, const std::filesystem::path& luauScript);

private:
    AppState& app_;
};
