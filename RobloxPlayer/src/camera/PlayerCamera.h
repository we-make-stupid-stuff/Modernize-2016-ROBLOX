// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PlayerCamera.h - Player-owned orbit + WASD/QE fly camera state and input.
//
//	TODOS: pan/zoom-to-cursor, touch gestures.
// ================================
#pragma once

#include "RobloxPlatform/platform/Input.h"

#include <set>
#include <utility>
#include <vector>

namespace RobloxPlatform {
namespace Renderer {
class VulkanRenderer;
} // namespace Renderer
} // namespace RobloxPlatform

// Spherical orbit around the camera target; default offset matches Vera eye (24,18,24).
struct OrbitState {
    float azimuth = 0.0f;
    float polar = 1.0f;
    float radius = 38.0f;
    bool dragging = false;
    bool hasLast = false;
    int lastX = 0;
    int lastY = 0;
};

class PlayerCamera {
public:
    PlayerCamera();

    // Feed one input event (real window events and synthetic test events share this handler).
    void applyInputEvent(const RobloxPlatform::Platform::InputEvent& event);

    // Fly keys move target (eye follows at orbit offset): full-3D forward v1, not horizontal-projected, no collision.
    void stepCamera(RobloxPlatform::Renderer::VulkanRenderer& renderer, float dtSeconds);

    // Spherical orbit offset from target to eye (azimuth/polar/radius).
    void orbitOffset(float offset[3]) const;

    // Eye = target + orbit offset.
    void eye(float outEye[3]) const;

    bool closeRequested() const { return closeRequested_; }

    const float* target() const { return target_; }

    const OrbitState& orbit() const { return orbit_; }

    // Pending Resize sizes (w,h), recreated once each in the PlayerApp loop.
    std::vector<std::pair<int, int>>& pendingResizes() { return pendingResizes_; }

    void clearPendingResizes() { pendingResizes_.clear(); }

    // Post-create reset: drop any drag state queued by create().
    void resetDragState() {
        orbit_.dragging = false;
        orbit_.hasLast = false;
    }

private:
    bool closeRequested_ = false;
    OrbitState orbit_;
    std::set<RobloxPlatform::Platform::KeyCode> heldKeys_; // live KeyDown keys, erased on KeyUp
    float target_[3] = {0.0f, 0.0f, 0.0f}; // orbit centre (Vera default target); fly keys translate it
    std::vector<std::pair<int, int>> pendingResizes_; // w,h per Resize event, recreated once each in loop
};
