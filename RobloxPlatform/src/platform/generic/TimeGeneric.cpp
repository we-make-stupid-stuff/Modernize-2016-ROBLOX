// ================================
// 	ROBLOX ENGINE REWRITE
// /
// 	TimeGeneric.cpp - generic steady_clock backend
// /
// 	TODOS: none
// ================================
#include "RobloxPlatform/platform/Time.h"

#include <chrono>

namespace RobloxPlatform {
namespace Platform {

double nowSeconds() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration<double>(now).count();
}

double deltaSeconds(double lastTimestamp) {
    const double delta = nowSeconds() - lastTimestamp;
    return delta > 0.0 ? delta : 0.0;
}

} // namespace Platform
} // namespace RobloxPlatform
