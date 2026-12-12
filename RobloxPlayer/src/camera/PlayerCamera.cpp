// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PlayerCamera.cpp - PlayerCamera implementation: drag/wheel/keys, stepCamera fly/orbit.
//
//	TODOS: pan/zoom-to-cursor, touch gestures.
// ================================
#include "camera/PlayerCamera.h"

#include "RobloxPlatform/renderer/vulkan/VulkanRenderer.h"

#include <algorithm>
#include <cmath>

namespace {

using RobloxPlatform::Platform::InputEvent;
using RobloxPlatform::Platform::InputEventType;
using RobloxPlatform::Platform::KeyCode;
using RobloxPlatform::Renderer::VulkanRenderer;

constexpr float kFlySpeedStudsPerSecond = 30.0f; // WASD/QE fly speed
constexpr float kMaxCameraDtSeconds = 0.05f; // stepCamera dt clamp (50ms)
constexpr float kOrbitFovYDeg = 60.0f; // matches Vera scene-camera default
constexpr float kOrbitMinRadius = 4.0f; // wheel clamp
constexpr float kOrbitMaxRadius = 200.0f; // wheel clamp
constexpr float kOrbitDragRadPerPixel = 0.005f; // drag sensitivity
constexpr float kOrbitMinPolar = 0.05f; // avoid gimbal poles
constexpr float kOrbitMaxPolar = 3.09159265f; // pi - kOrbitMinPolar approx

OrbitState defaultOrbitState() {
    const float radius = std::sqrt(1476.0f); // |(24,18,24)|
    OrbitState state;
    state.azimuth = std::atan2(24.0f, 24.0f);
    state.polar = std::acos(18.0f / radius);
    state.radius = radius;
    return state;
}

} // namespace

PlayerCamera::PlayerCamera()
    : orbit_(defaultOrbitState()) {
}

void PlayerCamera::applyInputEvent(const InputEvent& event) {
    switch (event.type) {
    case InputEventType::CloseRequested:
        closeRequested_ = true;
        break;
    case InputEventType::MouseButtonDown:
        orbit_.dragging = true;
        orbit_.hasLast = true;
        orbit_.lastX = event.mouseX;
        orbit_.lastY = event.mouseY;
        break;
    case InputEventType::MouseButtonUp:
        orbit_.dragging = false;
        orbit_.hasLast = false;
        break;
    case InputEventType::MouseMove:
        if (orbit_.dragging && orbit_.hasLast) {
            const float dx = static_cast<float>(event.mouseX - orbit_.lastX);
            const float dy = static_cast<float>(event.mouseY - orbit_.lastY);
            orbit_.azimuth -= dx * kOrbitDragRadPerPixel;
            orbit_.polar = std::clamp(orbit_.polar - dy * kOrbitDragRadPerPixel, kOrbitMinPolar, kOrbitMaxPolar);
            const float twoPi = 6.28318531f;
            float wrapped = std::fmod(orbit_.azimuth + 3.14159265f, twoPi);
            if (wrapped < 0.0f) {
                wrapped += twoPi;
            }
            orbit_.azimuth = wrapped - 3.14159265f;
            orbit_.lastX = event.mouseX;
            orbit_.lastY = event.mouseY;
        }
        break;
    case InputEventType::MouseWheel: {
        const float detents = static_cast<float>(event.wheelDelta) / 120.0f; // Win32 raw delta per notch
        if (detents != 0.0f) {
            orbit_.radius = std::clamp(orbit_.radius * std::pow(0.9f, detents), kOrbitMinRadius, kOrbitMaxRadius);
        }
        break;
    }
    case InputEventType::Resize:
        if (event.width > 0 && event.height > 0) {
            pendingResizes_.emplace_back(event.width, event.height);
        }
        break;
    case InputEventType::KeyDown:
        heldKeys_.insert(event.key); // auto-repeat KeyDowns are idempotent in a set
        break;
    case InputEventType::KeyUp:
        heldKeys_.erase(event.key);
        break;
    case InputEventType::FocusLost:
        heldKeys_.clear(); // avoid stuck fly keys after alt-tab
        break;
    default:
        break;
    }
}

void PlayerCamera::orbitOffset(float offset[3]) const {
    const float sinPolar = std::sin(orbit_.polar);
    offset[0] = orbit_.radius * sinPolar * std::sin(orbit_.azimuth);
    offset[1] = orbit_.radius * std::cos(orbit_.polar);
    offset[2] = orbit_.radius * sinPolar * std::cos(orbit_.azimuth);
}

void PlayerCamera::eye(float outEye[3]) const {
    float offset[3] = {0.0f, 0.0f, 0.0f};
    orbitOffset(offset);
    for (int i = 0; i < 3; ++i) {
        outEye[i] = target_[i] + offset[i];
    }
}

void PlayerCamera::stepCamera(VulkanRenderer& renderer, float dtSeconds) {
    const float dt = std::clamp(dtSeconds, 0.0f, kMaxCameraDtSeconds);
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
        const auto held = [this](KeyCode key) { return heldKeys_.count(key) > 0 ? 1.0f : 0.0f; };
        const float forward = held(KeyCode::W) - held(KeyCode::S);
        const float strafe = held(KeyCode::D) - held(KeyCode::A);
        const float vertical = held(KeyCode::E) - held(KeyCode::Q);
        const float step = kFlySpeedStudsPerSecond * dt;
        for (int i = 0; i < 3; ++i) {
            target_[i] += (dir[i] * forward + right[i] * strafe + (i == 1 ? vertical : 0.0f)) * step;
        }
    }
    float eye[3] = {0.0f, 0.0f, 0.0f};
    for (int i = 0; i < 3; ++i) {
        eye[i] = target_[i] + offset[i];
    }
    renderer.setSceneCamera(eye, target_, kOrbitFovYDeg);
}
