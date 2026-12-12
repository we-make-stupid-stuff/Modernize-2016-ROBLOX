// ================================
// 	ROBLOX ENGINE REWRITE
// /
// 	Window.h - backend-clean host window interface
// /
// 	TODOS: DPI scaling later
// ================================
#pragma once

#include "RobloxPlatform/platform/Input.h"

#include <cstdint>

namespace RobloxPlatform {
namespace Platform {

struct Rect {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
};

enum class WindowKind : std::int32_t {
    TopLevel,
    Child,
};

struct WindowDesc {
    WindowKind kind = WindowKind::TopLevel;
    NativeWindowHandle parent = nullptr; // required iff Child
    const char* title = "";              // UTF-8
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 800;
    std::int32_t height = 600;
    bool visible = false; // false = hidden-create
};

class Window {
public:
    Window() = default;
    ~Window(); // defined in backend TU

    Window(const Window& other) = delete;
    Window& operator=(const Window& other) = delete;
    Window(Window&& other) noexcept;
    Window& operator=(Window&& other) noexcept;

    // False on failure; re-create destroys live window first.
    bool create(const WindowDesc& desc);
    void destroy();
    bool isValid() const;
    NativeWindowHandle nativeHandle() const; // nullptr when invalid

    void show();
    void hide();
    bool isVisible() const;

    void setPosition(std::int32_t x, std::int32_t y);
    void setSize(std::int32_t width, std::int32_t height);
    void setRect(const Rect& rect); // position + size

    // Queries return false/zero when invalid.
    bool getPosition(std::int32_t& x, std::int32_t& y) const;      // screen or parent-client
    bool getSize(std::int32_t& width, std::int32_t& height) const; // whole-window size
    bool getClientRect(Rect& out) const;                           // client area
    bool getWindowRect(Rect& out) const;                           // screen coords

    // Pump step: drain messages; false on top-level quit.
    bool processEvents();

    InputQueue& inputQueue() { return queue_; }
    const InputQueue& inputQueue() const { return queue_; }
    void setInputCallback(InputCallback callback) { callback_ = callback; }

private:
    // Queue event + notify callback (backends only).
    void dispatchInput(const InputEvent& event) {
        queue_.push(event);
        if (callback_) {
            callback_(event);
        }
    }

    // Opaque backend state; nullptr = no window.
    void* impl_ = nullptr;
    void (*destroyImpl_)(void*) = nullptr;

    InputQueue queue_;
    InputCallback callback_;

    friend struct WindowImplAccess;
};

// Backend-only impl/event bridge; not consumer API.
struct WindowImplAccess {
    static void* implPtr(Window& window) { return window.impl_; }
    static void setImpl(Window& window, void* impl, void (*destroyImpl)(void*)) {
        window.impl_ = impl;
        window.destroyImpl_ = destroyImpl;
    }
    static void clearImpl(Window& window) {
        window.impl_ = nullptr;
        window.destroyImpl_ = nullptr;
    }
    static void dispatch(Window& window, const InputEvent& event) {
        window.dispatchInput(event);
    }
};

} // namespace Platform
} // namespace RobloxPlatform
