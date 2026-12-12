// ================================
// 	ROBLOX ENGINE REWRITE
//
//	LuauVM.h - RAII owner for one Luau lua_State (scripting).
//
//	TODOS: sandbox pass + resolver-backed runFile (ScriptContext layer).
// ================================

#pragma once

#include <functional>
#include <memory>
#include <string>

struct lua_State; // Opaque Luau handle (full definition in lua.h, .cpp only).

namespace RobloxPlatform::Scripting {

// Owns one lua_State (ctor creates, close/dtor destroys); movable, non-copyable, single-threaded.
class LuauVM {
public:
    // Sink for print(): one call per print(), args tab-joined, no trailing newline; empty = stdout.
    using PrintSink = std::function<void(const std::string& line)>;

    // Opens base/math/string/table only (see .cpp for the withheld set).
    explicit LuauVM(PrintSink sink = PrintSink{});

    // Closes the VM if still open (same as calling close()).
    ~LuauVM();

    LuauVM(const LuauVM&) = delete;
    LuauVM& operator=(const LuauVM&) = delete;
    LuauVM(LuauVM&& other) noexcept;
    LuauVM& operator=(LuauVM&& other) noexcept;

    // Compiles+runs source ("=LuauVM" chunk); false+*error on failure, VM stays usable.
    bool runString(const std::string& source, std::string* error = nullptr);

    // Runs pathUtf8 file (ifstream binary; resolver seam above); missing/empty = false+*error.
    bool runFile(const std::string& pathUtf8, std::string* error = nullptr);

    // Replaces the print sink (empty = stdout); effective from the next print().
    void setPrintSink(PrintSink sink);

    // Destroys the lua_State; idempotent; runString/runFile after close() fail with "LuauVM is closed".
    void close() noexcept;

    // True while the lua_State exists (false after close()/move-out).
    bool isOpen() const noexcept;

    // Opaque lua_State or nullptr; caller must not close it or use it after close()/move.
    lua_State* nativeHandle() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace RobloxPlatform::Scripting
