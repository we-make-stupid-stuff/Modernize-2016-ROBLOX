// ================================
// 	ROBLOX ENGINE REWRITE
//
//	Log.cpp - timestamped stderr line + printf-style formatting (moved verbatim from PlayerApp.cpp).
//
//	TODOS: log sink/levels/filtering.
// ================================
#include "RobloxPlatform/core/Log.h"

#include <chrono>
#include <cstdio>
#include <cstdarg>
#include <ctime>
#include <string>

namespace {

std::string timestampNow() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);
    std::tm tmv{};
#if defined(_WIN32)
    if (::localtime_s(&tmv, &tt) != 0) { // MSVC: global ::localtime_s, not std::
        return "??:??:??.???";
    }
#else
    if (std::localtime_r(&tt, &tmv) == nullptr) {
        return "??:??:??.???";
    }
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03lld", tmv.tm_hour,
                  tmv.tm_min, tmv.tm_sec,
                  static_cast<long long>(ms.count()));
    return buf;
}

} // namespace

namespace RobloxPlatform::Core {

// [<tag>] is caller-side; "player" reproduces the old PlayerApp line byte-identically.
void logLine(const char* tag, const std::string& message) {
    std::fprintf(stderr, "%s [%s] %s\n", timestampNow().c_str(),
                 tag != nullptr ? tag : "", message.c_str());
    std::fflush(stderr);
}

std::string formatString(const char* fmt, ...) {
    char buf[1024];
    std::va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return buf;
}

} // namespace RobloxPlatform::Core
