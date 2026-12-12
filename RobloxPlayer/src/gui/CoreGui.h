// ================================
// 	ROBLOX ENGINE REWRITE
//
//	CoreGui.h - Desktop 2016 CoreGui HUD (health bar, hotbar, backpack) over the Sui tree, GDI-painted.
//
//	TODOS: input routing (backpack/hotbar clicks), Humanoid health source.
// ================================
#pragma once

#include "RobloxPlatform/ui/Sui.h"

#include <windows.h>

#include <memory>
#include <string>

namespace RobloxPlatform {
namespace Assets {
class AssetResolver;
} // namespace Assets
} // namespace RobloxPlatform

// Owns the SuiDocument + widget tree for coregui.sui; the document outlives the widgets (widgets hold non-owning element pointers).
class CoreGui {
public:
    CoreGui() = default;
    CoreGui(const CoreGui&) = delete;
    CoreGui& operator=(const CoreGui&) = delete;

    // Resolve "coregui.sui" via the resolver, loadFromFile, buildTree ("win" spec; qt tag fallback while the factory rejects "win").
    bool load(const RobloxPlatform::Assets::AssetResolver& resolver, std::string& error);

    bool isLoaded() const { return loaded_; }

    // Factory backend tag that actually built the tree ("win", or "qt" on the fallback path).
    const std::string& backendTag() const { return backendTag_; }

    // SEAM(character wave): Humanoid health drives setHealth; v1 has no Humanoid, callers pass a static 100.
    void setHealth(int health);

    int health() const { return health_; }

    int healthMax() const { return healthMax_; }

    // Double-buffered paint: render the tree into a memory DC clipped to (width,height), then BitBlt onto the target DC.
    void paint(HDC targetDc, int width, int height);

    // Test proof helper: paint into a private memory DC (no window DC touched) and count green-dominant health-fill pixels.
    int countHealthPixels(int width, int height);

private:
    // Layout (with painter metrics) + tree paint into an already-selected compatible memory DC; returns false on bad size/DC.
    bool paintTree(HDC memoryDc, int width, int height);

    RobloxPlatform::UI::SuiDocument document_;
    std::unique_ptr<RobloxPlatform::UI::SuiWidget> rootWidget_;
    RobloxPlatform::UI::SuiProgressBarWidget* healthBar_ = nullptr;
    RobloxPlatform::UI::SuiLabelWidget* healthLabel_ = nullptr;
    std::string backendTag_;
    int healthMax_ = 100;
    int health_ = 100;
    bool loaded_ = false;
};
