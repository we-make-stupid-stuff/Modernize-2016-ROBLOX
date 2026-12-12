// ================================
// 	ROBLOX ENGINE REWRITE
//
//	Log.h - Core timestamped stderr logging + printf-style formatting.
//
//	TODOS: log sink/levels/filtering.
// ================================
#pragma once

#include <string>

namespace RobloxPlatform::Core {

// Write one timestamped stderr line "<HH:MM:SS.mmm> [<tag>] <message>"; tag is caller-side (e.g. "player").
void logLine(const char* tag, const std::string& message);

// printf-style formatting into a std::string (1024-byte buffer).
std::string formatString(const char* fmt, ...);

} // namespace RobloxPlatform::Core
