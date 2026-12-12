// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioCamera.cpp - Studio-owned orbit/fly camera state and input math.
//
//	TODOS: pan/zoom-to-cursor, touch gestures.
// ================================
#include "camera/StudioCamera.h"

#include <cmath>

namespace {

using RobloxPlatform::Platform::InputEvent;
using RobloxPlatform::Platform::InputEventType;
using RobloxPlatform::Platform::KeyCode;

constexpr float kDragRadPerPixel = 0.005f; // orbit drag sensitivity, rad/px (Pia wave-7)
constexpr float kMinRadius = 4.0f; // wheel clamp, studs
constexpr float kMaxRadius = 200.0f; // wheel clamp, studs
constexpr float kMinPolar = 0.05f; // avoid gimbal poles
constexpr float kMaxPolar = 3.09159265f; // pi - kMinPolar approx
constexpr float kMaxDtSeconds = 0.05f; // stepCamera dt clamp, seconds
constexpr float kFlySpeedStudsPerSecond = 30.0f; // WASD/QE fly speed

float clampFloat(float value, float lo, float hi) { return value < lo ? lo : (value > hi ? hi : value); }

} // namespace

bool StudioCamera::s_playMode = false;
std::function<void(const RobloxPlatform::Platform::InputEvent&)> StudioCamera::s_playKeySink;
std::function<bool(float outCenter[3])> StudioCamera::s_playFollowCenter;
float StudioCamera::s_currentAzimuth = 0.0f;

StudioCamera::StudioCamera()
    : azimuth_(std::atan2(24.0f, 24.0f)), polar_(std::acos(18.0f / std::sqrt(1476.0f))), radius_(std::sqrt(1476.0f)) {
    s_currentAzimuth = azimuth_; // play yaw source before any drag/step (single camera instance)
}

void StudioCamera::setPlayMode(bool on) {
    s_playMode = on;
}

void StudioCamera::setPlayKeySink(std::function<void(const RobloxPlatform::Platform::InputEvent&)> sink) {
    s_playKeySink = sink;
}

void StudioCamera::setPlayFollowCenter(std::function<bool(float outCenter[3])> centerFn) {
    s_playFollowCenter = centerFn;
}

float StudioCamera::currentAzimuth() {
    return s_currentAzimuth;
}

void StudioCamera::orbitOffset(float outOffset[3]) const {
    const float sinPolar = std::sin(polar_);
    outOffset[0] = radius_ * sinPolar * std::sin(azimuth_);
    outOffset[1] = radius_ * std::cos(polar_);
    outOffset[2] = radius_ * sinPolar * std::cos(azimuth_);
}

void StudioCamera::applyInputEvent(const InputEvent& event) {
    switch (event.type) {
    case InputEventType::MouseButtonDown:
        dragging_ = true;
        hasLast_ = true;
        lastX_ = event.mouseX;
        lastY_ = event.mouseY;
        break;
    case InputEventType::MouseButtonUp:
        dragging_ = false;
        hasLast_ = false;
        break;
    case InputEventType::MouseMove:
        if (dragging_ && hasLast_) {
            const float dx = static_cast<float>(event.mouseX - lastX_);
            const float dy = static_cast<float>(event.mouseY - lastY_);
            azimuth_ -= dx * kDragRadPerPixel;
            polar_ = clampFloat(polar_ - dy * kDragRadPerPixel, kMinPolar, kMaxPolar);
            const float twoPi = 6.28318531f;
            float wrapped = std::fmod(azimuth_ + 3.14159265f, twoPi);
            if (wrapped < 0.0f) {
                wrapped += twoPi;
            }
            azimuth_ = wrapped - 3.14159265f;
            s_currentAzimuth = azimuth_; // keep the play character yaw live in both backends
            lastX_ = event.mouseX;
            lastY_ = event.mouseY;
        }
        break;
    case InputEventType::MouseWheel: {
        const float detents = static_cast<float>(event.wheelDelta) / 120.0f; // Win32 raw delta per notch
        if (detents != 0.0f) {
            radius_ = clampFloat(radius_ * std::pow(0.9f, detents), kMinRadius, kMaxRadius);
        }
        break;
    }
    case InputEventType::KeyDown:
        if (s_playMode) { // play switch: WASD/Space drive the character, not fly keys
            if (s_playKeySink) {
                s_playKeySink(event);
            }
            break;
        }
        heldKeys_.insert(event.key); // auto-repeat KeyDowns are idempotent in a set
        break;
    case InputEventType::KeyUp:
        if (s_playMode) {
            if (s_playKeySink) {
                s_playKeySink(event);
            }
            break;
        }
        heldKeys_.erase(event.key);
        break;
    case InputEventType::FocusLost:
        if (s_playMode) {
            if (s_playKeySink) {
                s_playKeySink(event);
            }
            break;
        }
        heldKeys_.clear(); // avoid stuck fly keys after alt-tab
        break;
    default:
        break;
    }
}

void StudioCamera::stepCamera(float dtSeconds) {
    s_currentAzimuth = azimuth_; // Vulkan scene branch keeps the play yaw fresh here
    if (s_playMode) { // play follow: target = character centre, eye keeps the orbit offset (Vulkan caller only)
        float center[3] = {0.0f, 0.0f, 0.0f};
        if (s_playFollowCenter && s_playFollowCenter(center)) {
            for (int i = 0; i < 3; ++i) {
                target_[i] = center[i];
            }
        }
        return;
    }
    const float dt = clampFloat(dtSeconds, 0.0f, kMaxDtSeconds);
    float offset[3] = {0.0f, 0.0f, 0.0f};
    orbitOffset(offset);
    const float offsetLen = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
    if (dt > 0.0f && offsetLen > 0.000001f && !heldKeys_.empty()) {
        const float dir[3] = {-offset[0] / offsetLen, -offset[1] / offsetLen, -offset[2] / offsetLen};
        float right[3] = {-dir[2], 0.0f, dir[0]}; // cross(dir, up)
        const float rightLen = std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
        if (rightLen > 0.000001f) {
            right[0] /= rightLen;
            right[1] /= rightLen;
            right[2] /= rightLen;
        } else {
            right[0] = 0.0f;
            right[1] = 0.0f;
            right[2] = 0.0f;
        }
        const float forward = (heldKeys_.count(KeyCode::W) > 0 ? 1.0f : 0.0f) - (heldKeys_.count(KeyCode::S) > 0 ? 1.0f : 0.0f);
        const float strafe = (heldKeys_.count(KeyCode::D) > 0 ? 1.0f : 0.0f) - (heldKeys_.count(KeyCode::A) > 0 ? 1.0f : 0.0f);
        const float vertical = (heldKeys_.count(KeyCode::E) > 0 ? 1.0f : 0.0f) - (heldKeys_.count(KeyCode::Q) > 0 ? 1.0f : 0.0f);
        const float step = kFlySpeedStudsPerSecond * dt;
        for (int i = 0; i < 3; ++i) {
            target_[i] += (dir[i] * forward + right[i] * strafe + (i == 1 ? vertical : 0.0f)) * step;
        }
    }
}

void StudioCamera::eye(float outEye[3]) const {
    float offset[3] = {0.0f, 0.0f, 0.0f};
    orbitOffset(offset);
    for (int i = 0; i < 3; ++i) {
        outEye[i] = target_[i] + offset[i];
    }
}
