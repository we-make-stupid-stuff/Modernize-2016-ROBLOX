// ================================
// 	ROBLOX ENGINE REWRITE
// /
// 	TimeWin32.cpp - Win32 QPC steady clock
// /
// 	TODOS: none
// ================================
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "RobloxPlatform/platform/Time.h"

#include <mutex>

namespace RobloxPlatform {
namespace Platform {
namespace {

double frequencyHz() {
    static std::once_flag flag;
    static double freq = 1.0;
    std::call_once(flag, []() {
        LARGE_INTEGER value = {};
        if (QueryPerformanceFrequency(&value) != 0 && value.QuadPart > 0) {
            freq = static_cast<double>(value.QuadPart);
        }
    });
    return freq;
}

} // namespace

double nowSeconds() {
    LARGE_INTEGER counter = {};
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) / frequencyHz();
}

double deltaSeconds(double lastTimestamp) {
    const double delta = nowSeconds() - lastTimestamp;
    return delta > 0.0 ? delta : 0.0;
}

} // namespace Platform
} // namespace RobloxPlatform
