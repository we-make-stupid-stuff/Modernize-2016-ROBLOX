// ================================
// 	ROBLOX ENGINE REWRITE
// /
// 	WindowGeneric.cpp - headless null window backend
// /
// 	TODOS: none
// ================================
#include "RobloxPlatform/platform/Window.h"

#include <string>
#include <utility>

namespace RobloxPlatform {
namespace Platform {
namespace {

struct GenericWindowImpl {
    void* token = nullptr; // opaque fake handle
    int storageAnchor = 0; // fake-handle storage
    WindowKind kind = WindowKind::TopLevel;
    std::string title;
    Rect rect{}; // requested position+size
    bool visible = false;
};

void deleteGenericImpl(void* ptr) {
    delete static_cast<GenericWindowImpl*>(ptr);
}

GenericWindowImpl* implOf(Window& window) {
    return static_cast<GenericWindowImpl*>(WindowImplAccess::implPtr(window));
}
const GenericWindowImpl* implOf(const Window& window) {
    return static_cast<const GenericWindowImpl*>(
        WindowImplAccess::implPtr(const_cast<Window&>(window)));
}

} // namespace

Window::~Window() {
    destroy();
}

Window::Window(Window&& other) noexcept
    : impl_(other.impl_), destroyImpl_(other.destroyImpl_),
      queue_(std::move(other.queue_)), callback_(std::move(other.callback_)) {
    other.impl_ = nullptr;
    other.destroyImpl_ = nullptr;
}

Window& Window::operator=(Window&& other) noexcept {
    if (this != &other) {
        destroy();
        impl_ = other.impl_;
        destroyImpl_ = other.destroyImpl_;
        queue_ = std::move(other.queue_);
        callback_ = std::move(other.callback_);
        other.impl_ = nullptr;
        other.destroyImpl_ = nullptr;
    }
    return *this;
}

bool Window::create(const WindowDesc& desc) {
    destroy();
    if (desc.kind == WindowKind::Child && desc.parent == nullptr) {
        return false;
    }
    auto* impl = new GenericWindowImpl();
    impl->kind = desc.kind;
    impl->title = (desc.title != nullptr) ? desc.title : "";
    impl->rect = Rect{desc.x, desc.y, desc.width, desc.height};
    impl->visible = desc.visible;
    impl->token = &impl->storageAnchor;
    impl_ = impl;
    destroyImpl_ = &deleteGenericImpl;
    return true;
}

void Window::destroy() {
    if (impl_ != nullptr) {
        if (destroyImpl_ != nullptr) {
            destroyImpl_(impl_);
        }
        impl_ = nullptr;
        destroyImpl_ = nullptr;
    }
}

bool Window::isValid() const {
    return implOf(*this) != nullptr;
}

NativeWindowHandle Window::nativeHandle() const {
    const GenericWindowImpl* impl = implOf(*this);
    return (impl != nullptr) ? impl->token : nullptr;
}

void Window::show() {
    if (GenericWindowImpl* impl = implOf(*this)) {
        impl->visible = true;
    }
}

void Window::hide() {
    if (GenericWindowImpl* impl = implOf(*this)) {
        impl->visible = false;
    }
}

bool Window::isVisible() const {
    const GenericWindowImpl* impl = implOf(*this);
    return impl != nullptr && impl->visible;
}

void Window::setPosition(std::int32_t x, std::int32_t y) {
    if (GenericWindowImpl* impl = implOf(*this)) {
        impl->rect.x = x;
        impl->rect.y = y;
    }
}

void Window::setSize(std::int32_t width, std::int32_t height) {
    if (GenericWindowImpl* impl = implOf(*this)) {
        impl->rect.width = width;
        impl->rect.height = height;
    }
}

void Window::setRect(const Rect& rect) {
    if (GenericWindowImpl* impl = implOf(*this)) {
        impl->rect = rect;
    }
}

bool Window::getPosition(std::int32_t& x, std::int32_t& y) const {
    const GenericWindowImpl* impl = implOf(*this);
    if (impl == nullptr) {
        x = 0;
        y = 0;
        return false;
    }
    x = impl->rect.x;
    y = impl->rect.y;
    return true;
}

bool Window::getSize(std::int32_t& width, std::int32_t& height) const {
    const GenericWindowImpl* impl = implOf(*this);
    if (impl == nullptr) {
        width = 0;
        height = 0;
        return false;
    }
    width = impl->rect.width;
    height = impl->rect.height;
    return true;
}

bool Window::getClientRect(Rect& out) const {
    const GenericWindowImpl* impl = implOf(*this);
    if (impl == nullptr) {
        out = Rect{};
        return false;
    }
    // Headless: client rect = (0,0,size).
    out = Rect{0, 0, impl->rect.width, impl->rect.height};
    return true;
}

bool Window::getWindowRect(Rect& out) const {
    const GenericWindowImpl* impl = implOf(*this);
    if (impl == nullptr) {
        out = Rect{};
        return false;
    }
    out = impl->rect;
    return true;
}

bool Window::processEvents() {
    // No native queue headless; never quits.
    return true;
}

} // namespace Platform
} // namespace RobloxPlatform
