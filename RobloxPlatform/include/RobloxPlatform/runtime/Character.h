// ================================
// 	ROBLOX ENGINE REWRITE
//
//	Character.h - blocky R6-style player character: 6 Parts, gravity/ground/jump, WASD move.
//
//	TODOS: limb animation, facing rotation, side collision.
// ================================
#pragma once

#include "RobloxPlatform/platform/Input.h"
#include "RobloxPlatform/runtime/DataModel.h"

#include <array>
#include <cstddef>
#include <set>

namespace RobloxPlatform::Runtime {

class Character {
public:
    static constexpr std::size_t kPartCount = 6; // torso/head/2 arms/2 legs, no Model/R15
    static constexpr float kGravityStudsPerSecondSq = -50.0f; // chosen ~2016 gravity 196.2/4 arcade scale (v1)
    static constexpr float kJumpVelocityStudsPerSecond = 25.0f; // Space KeyDown while grounded
    static constexpr float kMoveSpeedStudsPerSecond = 16.0f; // classic walk speed, camera-yaw relative
    static constexpr float kHeightStuds = 4.0f; // legs 1 + torso 2 + head 1 studs
    static constexpr float kHalfHeightStuds = kHeightStuds * 0.5f; // origin is the character centre

    // Spawn 6 Parts under workspace (null workspace: owned synthetic DataModel+Workspace+ground); false if no workspace.
    bool buildCharacter(Instance* workspace);

    // Track WASD held keys + Space jump edge (FocusLost clears); non-key events ignored.
    void applyInputEvent(const RobloxPlatform::Platform::InputEvent& event);

    // One physics step: WASD vs camera yaw, gravity, ground snap, jump; part CFrames rewritten identity-rotation.
    void step(float dtSeconds, float cameraYawRadians);

    bool built() const { return built_; }
    bool grounded() const { return grounded_; }
    int jumps() const { return jumps_; }
    float velocityY() const { return velocityY_; }
    std::size_t partCount() const { return built_ ? kPartCount : std::size_t{0}; }
    Vec3 origin() const { return origin_; }
    Workspace* workspace() const { return workspace_; }

private:
    // Max top (posY+sizeY/2) of non-character Parts whose XZ bounds contain (x,z); axis-aligned only (v1).
    float groundTopAt(float x, float z, bool& found) const;

    bool isOwnPart(const Instance* part) const;

    void addSyntheticGround(); // 512x20x512 at y=0 (top y=10) under the spawn point

    void updatePartCFrames(); // origin + stored per-part offset, identity rotation (v1)

    InstancePtr syntheticDataModel_; // owned only when buildCharacter got a null workspace
    Workspace* workspace_ = nullptr;
    std::array<Instance*, kPartCount> parts_{};
    std::set<RobloxPlatform::Platform::KeyCode> heldKeys_; // own WASD tracking (PlayerCamera fly keys stay separate)
    Vec3 origin_{}; // character centre in studs
    float velocityY_ = 0.0f;
    bool grounded_ = false;
    bool built_ = false;
    bool jumpQueued_ = false; // Space KeyDown edge, consumed (not buffered) by the next step
    bool loggedFirstLanding_ = false;
    int jumps_ = 0;
};

} // namespace RobloxPlatform::Runtime
