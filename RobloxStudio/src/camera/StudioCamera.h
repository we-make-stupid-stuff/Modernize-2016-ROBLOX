// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioCamera.h - Studio-owned orbit/fly camera state and input math.
//
//	TODOS: pan/zoom-to-cursor, touch gestures.
// ================================
#pragma once

#include "RobloxPlatform/platform/Input.h"

#include <functional>
#include <set>

class StudioCamera {
public:
    StudioCamera();

    // Feed one platform input event (drag/wheel/held keys); Resize/Close are the viewport's, ignored here.
    void applyInputEvent(const RobloxPlatform::Platform::InputEvent& event);

    // Advance fly keys for dtSeconds (clamped inside); eye follows target at the orbit offset.
    void stepCamera(float dtSeconds);

    void eye(float outEye[3]) const;
    void target(float outTarget[3]) const { outTarget[0] = target_[0]; outTarget[1] = target_[1]; outTarget[2] = target_[2]; }
    float fovYDeg() const { return fovYDeg_; }
    float azimuth() const { return azimuth_; } // orbit yaw, also the play character yaw source

    // Play switch (#55): static because the viewport-owned camera instance is unreachable from StudioApp.
    static void setPlayMode(bool on);
    static void setPlayKeySink(std::function<void(const RobloxPlatform::Platform::InputEvent&)> sink);
    static void setPlayFollowCenter(std::function<bool(float outCenter[3])> centerFn);
    static float currentAzimuth(); // last azimuth from any camera event/step (single-instance app)

private:
    // Spherical orbit around target_; default offset is Vera's eye (24,18,24), fov 60.
    void orbitOffset(float outOffset[3]) const;

    float azimuth_ = 0.0f;
    float polar_ = 1.0f;
    float radius_ = 38.0f;
    float target_[3] = {0.0f, 0.0f, 0.0f};
    float fovYDeg_ = 60.0f;
    bool dragging_ = false;
    bool hasLast_ = false;
    int lastX_ = 0;
    int lastY_ = 0;
    std::set<RobloxPlatform::Platform::KeyCode> heldKeys_; // live KeyDown keys, erased on KeyUp
    static bool s_playMode; // when on: WASD/Space route to the sink (character), target follows its centre
    static std::function<void(const RobloxPlatform::Platform::InputEvent&)> s_playKeySink;
    static std::function<bool(float outCenter[3])> s_playFollowCenter;
    static float s_currentAzimuth;
};
