// ================================
// 	ROBLOX ENGINE REWRITE
//
//	Character.cpp - build the 6 block parts, integrate gravity/ground/jump/WASD, rewrite part CFrames.
//
//	TODOS: limb animation, facing rotation, side collision.
// ================================
#include "RobloxPlatform/runtime/Character.h"

#include "RobloxPlatform/core/Log.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace RobloxPlatform::Runtime {

namespace {

using RobloxPlatform::Platform::InputEvent;
using RobloxPlatform::Platform::InputEventType;
using RobloxPlatform::Platform::KeyCode;
using RobloxPlatform::Runtime::Color3;
using RobloxPlatform::Runtime::CFrame;
using RobloxPlatform::Runtime::Instance;
using RobloxPlatform::Runtime::InstancePtr;
using RobloxPlatform::Runtime::Vec3;
using RobloxPlatform::Runtime::Workspace;
using RobloxPlatform::Runtime::createInstance;

constexpr float kMaxStepDtSeconds = 0.05f; // step dt clamp (50ms), same policy as stepCamera
constexpr float kSpawnDropStuds = 10.0f; // spawn this far above the ground top at (0,0)
constexpr float kGroundEpsilon = 0.001f; // prev-feet tolerance for landing on a top surface

struct PartDef {
    const char* name;
    Vec3 size; // studs
    Vec3 offset; // from character centre (origin), identity rotation (v1)
    Color3 color;
};

// Classic 2016 noob colors (approx): yellow head/arms, blue torso, yellowish-green legs.
constexpr Color3 kNoobYellow{0.9608f, 0.8039f, 0.1882f}; // F5CD30
constexpr Color3 kNoobBlue{0.0510f, 0.4118f, 0.6745f}; // 0D69AC
constexpr Color3 kNoobGreen{0.6431f, 0.7412f, 0.2784f}; // A4BD47

// Sizes/offsets: legs 1x1x1, torso 2x2x1, arms 1x2x1 at x=+-1.5, head 1x1x1; total height 4 studs.
constexpr PartDef kPartDefs[Character::kPartCount] = {
    {"CharHead", {1.0f, 1.0f, 1.0f}, {0.0f, 1.5f, 0.0f}, kNoobYellow},
    {"CharTorso", {2.0f, 2.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, kNoobBlue},
    {"CharLeftArm", {1.0f, 2.0f, 1.0f}, {-1.5f, 0.0f, 0.0f}, kNoobYellow},
    {"CharRightArm", {1.0f, 2.0f, 1.0f}, {1.5f, 0.0f, 0.0f}, kNoobYellow},
    {"CharLeftLeg", {1.0f, 1.0f, 1.0f}, {-0.5f, -1.5f, 0.0f}, kNoobGreen},
    {"CharRightLeg", {1.0f, 1.0f, 1.0f}, {0.5f, -1.5f, 0.0f}, kNoobGreen},
};

} // namespace

bool Character::buildCharacter(Instance* workspace) {
    if (built_) {
        return true; // one character per PlayerApp run (v1)
    }
    if (workspace != nullptr) {
        workspace_ = static_cast<Workspace*>(workspace);
    } else {
        syntheticDataModel_ = createInstance("DataModel"); // owned synthetic root (no place loaded)
        syntheticDataModel_->addChild(createInstance("Workspace"));
        workspace_ = static_cast<Workspace*>(syntheticDataModel_->findFirstChildOfClass("Workspace"));
    }
    if (workspace_ == nullptr) {
        return false;
    }
    bool groundFound = false;
    float groundTop = groundTopAt(0.0f, 0.0f, groundFound);
    if (!groundFound) {
        addSyntheticGround(); // spawn over void: synthetic plate so the fall has a floor (v1)
        groundTop = groundTopAt(0.0f, 0.0f, groundFound);
    }
    origin_ = {0.0f, groundTop + kHalfHeightStuds + kSpawnDropStuds, 0.0f};
    velocityY_ = 0.0f;
    grounded_ = false;
    for (std::size_t i = 0; i < kPartCount; ++i) {
        InstancePtr part = createInstance("Part");
        part->setName(kPartDefs[i].name);
        part->setProperty("Size", kPartDefs[i].size);
        part->setProperty("Color", kPartDefs[i].color);
        part->setProperty("Anchored", true); // kinematic: CFrames follow origin_ each step
        Instance* raw = part.get();
        workspace_->addChild(std::move(part)); // Parts parent straight to Workspace (no Model, v1)
        parts_[i] = raw;
    }
    built_ = true;
    updatePartCFrames();
    return true;
}

void Character::applyInputEvent(const InputEvent& event) {
    switch (event.type) {
    case InputEventType::KeyDown:
        heldKeys_.insert(event.key); // auto-repeat KeyDowns are idempotent in a set
        if (event.key == KeyCode::Space && !event.repeat) {
            jumpQueued_ = true; // jump edge; repeat KeyDowns do not re-queue
        }
        break;
    case InputEventType::KeyUp:
        heldKeys_.erase(event.key);
        break;
    case InputEventType::FocusLost:
        heldKeys_.clear(); // avoid stuck move keys after alt-tab
        jumpQueued_ = false;
        break;
    default:
        break;
    }
}

void Character::step(float dtSeconds, float cameraYawRadians) {
    if (!built_) {
        return;
    }
    const float dt = std::clamp(dtSeconds, 0.0f, kMaxStepDtSeconds);
    const float prevFeetY = origin_.y - kHalfHeightStuds;
    const auto held = [this](KeyCode key) { return heldKeys_.count(key) > 0 ? 1.0f : 0.0f; };
    const float sinYaw = std::sin(cameraYawRadians);
    const float cosYaw = std::cos(cameraYawRadians);
    const float forward = held(KeyCode::W) - held(KeyCode::S);
    const float strafe = held(KeyCode::D) - held(KeyCode::A);
    const float moveStep = kMoveSpeedStudsPerSecond * dt; // per-axis sum, no diagonal normalization (v1)
    origin_.x += (-sinYaw * forward + cosYaw * strafe) * moveStep; // horizontal fwd/right from camera yaw
    origin_.z += (-cosYaw * forward - sinYaw * strafe) * moveStep;
    if (jumpQueued_) {
        jumpQueued_ = false; // consumed this step either way (no jump buffering, v1)
        if (grounded_) {
            velocityY_ = kJumpVelocityStudsPerSecond;
            grounded_ = false;
            ++jumps_;
        }
    }
    velocityY_ += kGravityStudsPerSecondSq * dt;
    origin_.y += velocityY_ * dt;
    bool groundFound = false;
    const float groundY = groundTopAt(origin_.x, origin_.z, groundFound);
    if (groundFound && velocityY_ <= 0.0f && origin_.y - kHalfHeightStuds <= groundY && prevFeetY >= groundY - kGroundEpsilon) {
        origin_.y = groundY + kHalfHeightStuds; // land: feet on the top surface, centre half-height above
        velocityY_ = 0.0f;
        if (!grounded_ && !loggedFirstLanding_) {
            loggedFirstLanding_ = true; // spec: log the first landing only, once
            Core::logLine("player", Core::formatString("character landed y=%.3f", static_cast<double>(origin_.y)));
        }
        grounded_ = true;
    } else {
        grounded_ = false; // airborne, jumped, or walked off the edge (no floor at this XZ)
    }
    updatePartCFrames();
}

float Character::groundTopAt(float x, float z, bool& found) const {
    found = false;
    float top = 0.0f;
    if (workspace_ == nullptr) {
        return top;
    }
    for (Instance* part : workspace_->parts()) {
        if (isOwnPart(part)) {
            continue; // the character's own parts are never its floor
        }
        const Vec3 size = part->partSize();
        const Vec3 pos = part->partCFrame().position; // rotation ignored for bounds (axis-aligned v1)
        if (x < pos.x - size.x * 0.5f || x > pos.x + size.x * 0.5f || z < pos.z - size.z * 0.5f || z > pos.z + size.z * 0.5f) {
            continue;
        }
        const float candidate = pos.y + size.y * 0.5f;
        if (!found || candidate > top) {
            top = candidate;
        }
        found = true;
    }
    return top;
}

bool Character::isOwnPart(const Instance* part) const {
    for (const Instance* own : parts_) {
        if (own == part) {
            return true;
        }
    }
    return false;
}

void Character::addSyntheticGround() {
    InstancePtr ground = createInstance("Part");
    ground->setName("CharSyntheticGround");
    ground->setProperty("Size", Vec3{512.0f, 20.0f, 512.0f});
    ground->setProperty("Color", Color3{0.3882f, 0.3725f, 0.3843f}); // Dark stone grey, like the fixture plate
    CFrame groundCFrame;
    groundCFrame.position = {0.0f, 0.0f, 0.0f}; // top at y=10, mirroring a centred BasePlate
    ground->setProperty("CFrame", groundCFrame);
    ground->setProperty("Anchored", true);
    workspace_->addChild(std::move(ground));
}

void Character::updatePartCFrames() {
    for (std::size_t i = 0; i < kPartCount; ++i) {
        if (parts_[i] == nullptr) {
            continue;
        }
        CFrame partCFrame; // identity rotation (v1: character never turns)
        partCFrame.position = {origin_.x + kPartDefs[i].offset.x, origin_.y + kPartDefs[i].offset.y, origin_.z + kPartDefs[i].offset.z};
        parts_[i]->setProperty("CFrame", partCFrame);
    }
}

} // namespace RobloxPlatform::Runtime
