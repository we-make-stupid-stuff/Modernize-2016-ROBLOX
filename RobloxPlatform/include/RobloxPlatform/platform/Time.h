// ================================
// 	ROBLOX ENGINE REWRITE
// /
// 	Time.h - monotonic steady clock interface
// /
// 	TODOS: none
// ================================
#pragma once

namespace RobloxPlatform {
namespace Platform {

// Monotonic steady-clock seconds, arbitrary epoch.
double nowSeconds();

// Elapsed since lastTimestamp; clamped >= 0.
double deltaSeconds(double lastTimestamp);

// Convenience monotonic timer.
class SteadyTimer {
public:
    SteadyTimer() : start_(nowSeconds()), lastDelta_(start_) {}

    void reset() {
        start_ = nowSeconds();
        lastDelta_ = start_;
    }

    double elapsedSeconds() const { return ::RobloxPlatform::Platform::deltaSeconds(start_); }

    // Since construction/reset or last delta call.
    double deltaSeconds() {
        const double now = nowSeconds();
        const double delta = ::RobloxPlatform::Platform::deltaSeconds(lastDelta_);
        lastDelta_ = now;
        return delta;
    }

private:
    double start_;
    double lastDelta_;
};

} // namespace Platform
} // namespace RobloxPlatform
