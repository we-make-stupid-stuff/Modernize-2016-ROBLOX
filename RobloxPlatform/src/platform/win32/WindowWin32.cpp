// ================================
// 	ROBLOX ENGINE REWRITE
// /
// 	WindowWin32.cpp - Win32 window/input backend
// /
// 	TODOS: DPI/RawInput later
// ================================
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>

#include "RobloxPlatform/platform/Time.h"
#include "RobloxPlatform/platform/Window.h"

#include <mutex>
#include <string>
#include <utility>

namespace RobloxPlatform {
namespace Platform {
namespace {

struct Win32WindowImpl {
    HWND hwnd = nullptr;
    Window* owner = nullptr;
    WindowKind kind = WindowKind::TopLevel;
    bool quitRequested = false;
};

void deleteWin32Impl(void* ptr) {
    delete static_cast<Win32WindowImpl*>(ptr);
}

constexpr const wchar_t* kWindowClassName = L"RobloxPlatformWindow";

KeyCode vkToKeyCode(WPARAM vk) {
    switch (vk) {
    case VK_ESCAPE: return KeyCode::Escape;
    case VK_RETURN: return KeyCode::Enter;
    case VK_TAB: return KeyCode::Tab;
    case VK_SPACE: return KeyCode::Space;
    case VK_BACK: return KeyCode::Backspace;
    case VK_DELETE: return KeyCode::Delete;
    case VK_INSERT: return KeyCode::Insert;
    case VK_HOME: return KeyCode::Home;
    case VK_END: return KeyCode::End;
    case VK_PRIOR: return KeyCode::PageUp;
    case VK_NEXT: return KeyCode::PageDown;
    case VK_LEFT: return KeyCode::Left;
    case VK_RIGHT: return KeyCode::Right;
    case VK_UP: return KeyCode::Up;
    case VK_DOWN: return KeyCode::Down;
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return KeyCode::Shift;
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return KeyCode::Control;
    case VK_MENU: case VK_LMENU: case VK_RMENU: return KeyCode::Alt;
    case VK_LWIN: case VK_RWIN: return KeyCode::Meta;
    case VK_F1: return KeyCode::F1;
    case VK_F2: return KeyCode::F2;
    case VK_F3: return KeyCode::F3;
    case VK_F4: return KeyCode::F4;
    case VK_F5: return KeyCode::F5;
    case VK_F6: return KeyCode::F6;
    case VK_F7: return KeyCode::F7;
    case VK_F8: return KeyCode::F8;
    case VK_F9: return KeyCode::F9;
    case VK_F10: return KeyCode::F10;
    case VK_F11: return KeyCode::F11;
    case VK_F12: return KeyCode::F12;
    default: break;
    }
    if (vk >= 'A' && vk <= 'Z') {
        // KeyCode A..Z contiguous from Unknown+1.
        return static_cast<KeyCode>(static_cast<std::int32_t>(KeyCode::A) +
                                    static_cast<std::int32_t>(vk - 'A'));
    }
    if (vk >= '0' && vk <= '9') {
        return static_cast<KeyCode>(static_cast<std::int32_t>(KeyCode::Num0) +
                                    static_cast<std::int32_t>(vk - '0'));
    }
    return KeyCode::Unknown;
}

void fillModifiers(InputEvent& event) {
    event.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    event.control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    event.alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    event.meta = (GetKeyState(VK_LWIN) & 0x8000) != 0 ||
                 (GetKeyState(VK_RWIN) & 0x8000) != 0;
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    Window* window =
        reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
        window = static_cast<Window*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(window));
    }
    if (window == nullptr) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    auto* impl = static_cast<Win32WindowImpl*>(WindowImplAccess::implPtr(*window));

    InputEvent event;
    event.timestampSeconds = nowSeconds();
    fillModifiers(event);

    switch (message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        event.type = InputEventType::KeyDown;
        event.key = vkToKeyCode(wParam);
        event.repeat = (lParam & (1LL << 30)) != 0;
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        event.type = InputEventType::KeyUp;
        event.key = vkToKeyCode(wParam);
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_CHAR:
        event.type = InputEventType::Character;
        event.character = static_cast<std::uint32_t>(wParam);
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_MOUSEMOVE:
        event.type = InputEventType::MouseMove;
        event.mouseX = GET_X_LPARAM(lParam);
        event.mouseY = GET_Y_LPARAM(lParam);
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        event.type = InputEventType::MouseButtonDown;
        event.button = (message == WM_LBUTTONDOWN) ? MouseButton::Left
                     : (message == WM_RBUTTONDOWN) ? MouseButton::Right
                                                    : MouseButton::Middle;
        event.mouseX = GET_X_LPARAM(lParam);
        event.mouseY = GET_Y_LPARAM(lParam);
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
        event.type = InputEventType::MouseButtonUp;
        event.button = (message == WM_LBUTTONUP) ? MouseButton::Left
                     : (message == WM_RBUTTONUP) ? MouseButton::Right
                                                  : MouseButton::Middle;
        event.mouseX = GET_X_LPARAM(lParam);
        event.mouseY = GET_Y_LPARAM(lParam);
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_MOUSEWHEEL:
        event.type = InputEventType::MouseWheel;
        event.wheelDelta = GET_WHEEL_DELTA_WPARAM(wParam);
        event.mouseX = GET_X_LPARAM(lParam);
        event.mouseY = GET_Y_LPARAM(lParam);
        // Screen coords -> client coords for wheel events.
        {
            POINT pt = {event.mouseX, event.mouseY};
            ScreenToClient(hwnd, &pt);
            event.mouseX = pt.x;
            event.mouseY = pt.y;
        }
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_SIZE:
        event.type = InputEventType::Resize;
        event.width = LOWORD(lParam);
        event.height = HIWORD(lParam);
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_CLOSE:
        event.type = InputEventType::CloseRequested;
        WindowImplAccess::dispatch(*window, event);
        break; // fall through to DefWindowProc -> WM_DESTROY
    case WM_SETFOCUS:
        event.type = InputEventType::FocusGained;
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_KILLFOCUS:
        event.type = InputEventType::FocusLost;
        WindowImplAccess::dispatch(*window, event);
        break;
    case WM_DESTROY:
        if (impl != nullptr && impl->kind == WindowKind::TopLevel) {
            impl->quitRequested = true;
            PostQuitMessage(0);
        }
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

bool registerWindowClassOnce() {
    static std::once_flag flag;
    static bool registered = false;
    std::call_once(flag, []() {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
        wc.lpfnWndProc = windowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = kWindowClassName;
        registered = RegisterClassExW(&wc) != 0 ||
                     GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    });
    return registered;
}

std::wstring utf8ToWide(const char* utf8) {
    if (utf8 == nullptr || utf8[0] == '\0') {
        return L"";
    }
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (length <= 0) {
        return L"";
    }
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide.data(), length);
    wide.resize(static_cast<std::size_t>(length - 1)); // drop NUL terminator
    return wide;
}

Win32WindowImpl* implOf(Window& window) {
    return static_cast<Win32WindowImpl*>(WindowImplAccess::implPtr(window));
}
const Win32WindowImpl* implOf(const Window& window) {
    // const_cast safe: read-only here.
    return static_cast<const Win32WindowImpl*>(
        WindowImplAccess::implPtr(const_cast<Window&>(window)));
}

} // namespace

// Window members (one backend only).

Window::~Window() {
    destroy();
}

Window::Window(Window&& other) noexcept
    : impl_(other.impl_), destroyImpl_(other.destroyImpl_),
      queue_(std::move(other.queue_)), callback_(std::move(other.callback_)) {
    other.impl_ = nullptr;
    other.destroyImpl_ = nullptr;
    if (impl_ != nullptr) {
        static_cast<Win32WindowImpl*>(impl_)->owner = this;
        SetWindowLongPtrW(static_cast<Win32WindowImpl*>(impl_)->hwnd,
                          GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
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
        if (impl_ != nullptr) {
            static_cast<Win32WindowImpl*>(impl_)->owner = this;
            SetWindowLongPtrW(static_cast<Win32WindowImpl*>(impl_)->hwnd,
                              GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        }
    }
    return *this;
}

bool Window::create(const WindowDesc& desc) {
    destroy();
    if (desc.kind == WindowKind::Child && desc.parent == nullptr) {
        return false;
    }
    if (!registerWindowClassOnce()) {
        return false;
    }
    DWORD style = 0;
    DWORD exStyle = 0;
    HWND parentHwnd = nullptr;
    if (desc.kind == WindowKind::Child) {
        style = WS_CHILD | WS_CLIPSIBLINGS;
        parentHwnd = static_cast<HWND>(desc.parent);
    } else {
        style = WS_OVERLAPPEDWINDOW;
    }
    if (desc.visible) {
        style |= WS_VISIBLE;
    }
    auto* impl = new Win32WindowImpl();
    impl->owner = this;
    impl->kind = desc.kind;
    impl->hwnd = CreateWindowExW(
        exStyle, kWindowClassName, utf8ToWide(desc.title).c_str(), style,
        desc.x, desc.y, desc.width, desc.height, parentHwnd, nullptr,
        GetModuleHandleW(nullptr), this);
    if (impl->hwnd == nullptr) {
        delete impl;
        return false;
    }
    impl_ = impl;
    destroyImpl_ = &deleteWin32Impl;
    return true;
}

void Window::destroy() {
    if (impl_ != nullptr) {
        auto* impl = static_cast<Win32WindowImpl*>(impl_);
        if (impl->hwnd != nullptr) {
            DestroyWindow(impl->hwnd);
            impl->hwnd = nullptr;
        }
        if (destroyImpl_ != nullptr) {
            destroyImpl_(impl_);
        }
        impl_ = nullptr;
        destroyImpl_ = nullptr;
    }
}

bool Window::isValid() const {
    const Win32WindowImpl* impl = implOf(*this);
    return impl != nullptr && impl->hwnd != nullptr;
}

NativeWindowHandle Window::nativeHandle() const {
    const Win32WindowImpl* impl = implOf(*this);
    return (impl != nullptr) ? static_cast<NativeWindowHandle>(impl->hwnd)
                             : nullptr;
}

void Window::show() {
    if (Win32WindowImpl* impl = implOf(*this)) {
        ShowWindow(impl->hwnd, SW_SHOW);
    }
}

void Window::hide() {
    if (Win32WindowImpl* impl = implOf(*this)) {
        ShowWindow(impl->hwnd, SW_HIDE);
    }
}

bool Window::isVisible() const {
    const Win32WindowImpl* impl = implOf(*this);
    return impl != nullptr && impl->hwnd != nullptr &&
           IsWindowVisible(impl->hwnd) != FALSE;
}

void Window::setPosition(std::int32_t x, std::int32_t y) {
    if (Win32WindowImpl* impl = implOf(*this)) {
        SetWindowPos(impl->hwnd, nullptr, x, y, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void Window::setSize(std::int32_t width, std::int32_t height) {
    if (Win32WindowImpl* impl = implOf(*this)) {
        SetWindowPos(impl->hwnd, nullptr, 0, 0, width, height,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void Window::setRect(const Rect& rect) {
    if (Win32WindowImpl* impl = implOf(*this)) {
        SetWindowPos(impl->hwnd, nullptr, rect.x, rect.y, rect.width,
                     rect.height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

bool Window::getPosition(std::int32_t& x, std::int32_t& y) const {
    const Win32WindowImpl* impl = implOf(*this);
    if (impl == nullptr || impl->hwnd == nullptr) {
        x = 0;
        y = 0;
        return false;
    }
    RECT rect = {};
    GetWindowRect(impl->hwnd, &rect);
    x = rect.left;
    y = rect.top;
    return true;
}

bool Window::getSize(std::int32_t& width, std::int32_t& height) const {
    const Win32WindowImpl* impl = implOf(*this);
    if (impl == nullptr || impl->hwnd == nullptr) {
        width = 0;
        height = 0;
        return false;
    }
    RECT rect = {};
    GetWindowRect(impl->hwnd, &rect);
    width = rect.right - rect.left;
    height = rect.bottom - rect.top;
    return true;
}

bool Window::getClientRect(Rect& out) const {
    const Win32WindowImpl* impl = implOf(*this);
    if (impl == nullptr || impl->hwnd == nullptr) {
        out = Rect{};
        return false;
    }
    RECT rect = {};
    GetClientRect(impl->hwnd, &rect);
    out.x = rect.left;
    out.y = rect.top;
    out.width = rect.right - rect.left;
    out.height = rect.bottom - rect.top;
    return true;
}

bool Window::getWindowRect(Rect& out) const {
    const Win32WindowImpl* impl = implOf(*this);
    if (impl == nullptr || impl->hwnd == nullptr) {
        out = Rect{};
        return false;
    }
    RECT rect = {};
    GetWindowRect(impl->hwnd, &rect);
    out.x = rect.left;
    out.y = rect.top;
    out.width = rect.right - rect.left;
    out.height = rect.bottom - rect.top;
    return true;
}

bool Window::processEvents() {
    MSG message = {};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0) {
        if (message.message == WM_QUIT) {
            if (Win32WindowImpl* impl = implOf(*this)) {
                impl->quitRequested = true;
            }
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    const Win32WindowImpl* impl = implOf(*this);
    return impl == nullptr || !impl->quitRequested;
}

} // namespace Platform
} // namespace RobloxPlatform
