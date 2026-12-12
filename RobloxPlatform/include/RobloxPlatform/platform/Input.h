// ================================
// 	ROBLOX ENGINE REWRITE
// /
// 	Input.h - backend-clean input events + FIFO queue
// /
// 	TODOS: RawInput/gamepad later
// ================================
#pragma once

#include <cstdint>
#include <deque>
#include <functional>

namespace RobloxPlatform {
namespace Platform {

// Opaque native handle; nullptr = none.
using NativeWindowHandle = void*;

// Stable backend-neutral keys; NOT Win32 VK codes.
enum class KeyCode : std::int32_t {
    Unknown = 0,
    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4,
    Num5, Num6, Num7, Num8, Num9,
    Escape, Enter, Tab, Space, Backspace, Delete, Insert,
    Home, End, PageUp, PageDown,
    Left, Right, Up, Down,
    Shift, Control, Alt, Meta,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
};

enum class MouseButton : std::int32_t {
    None = 0,
    Left,
    Right,
    Middle,
    X1,
    X2,
};

enum class InputEventType : std::int32_t {
    None = 0,
    KeyDown,
    KeyUp,
    Character,      // UTF-32 code point in character
    MouseMove,
    MouseButtonDown,
    MouseButtonUp,
    MouseWheel,     // wheel detents in wheelDelta
    Resize,         // new size in width/height
    CloseRequested, // WM_CLOSE equivalent
    FocusGained,
    FocusLost,
};

struct InputEvent {
    InputEventType type = InputEventType::None;
    KeyCode key = KeyCode::Unknown;
    std::uint32_t character = 0; // valid when type == Character
    MouseButton button = MouseButton::None;
    std::int32_t mouseX = 0;     // client-area pixels
    std::int32_t mouseY = 0;     // client-area pixels
    std::int32_t wheelDelta = 0; // valid when type == MouseWheel
    std::int32_t width = 0;      // valid when type == Resize
    std::int32_t height = 0;     // valid when type == Resize
    bool shift = false;
    bool control = false;
    bool alt = false;
    bool meta = false;
    bool repeat = false;         // auto-repeat KeyDown
    double timestampSeconds = 0.0; // steady-clock seconds (Time.h)
};

// Optional consumer callback; events also queued.
using InputCallback = std::function<void(const InputEvent&)>;

// FIFO queue, header-only, same-thread only.
class InputQueue {
public:
    void push(const InputEvent& event) { queue_.push_back(event); }
    void clear() { queue_.clear(); }
    bool empty() const { return queue_.empty(); }
    std::size_t size() const { return queue_.size(); }

    // Copy-and-pop front; false when empty.
    bool poll(InputEvent& out) {
        if (queue_.empty()) {
            return false;
        }
        out = queue_.front();
        queue_.pop_front();
        return true;
    }

    const InputEvent* peek() const {
        return queue_.empty() ? nullptr : &queue_.front();
    }

private:
    std::deque<InputEvent> queue_;
};

} // namespace Platform
} // namespace RobloxPlatform
