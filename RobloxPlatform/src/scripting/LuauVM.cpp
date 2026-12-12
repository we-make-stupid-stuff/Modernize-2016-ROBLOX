// ================================
// 	ROBLOX ENGINE REWRITE
//
//	LuauVM.cpp - LuauVM embed impl (Luau headers live here only).
//
//	TODOS: sandbox pass in ScriptContext layer; resolver-backed file loading.
// ================================

#include "RobloxPlatform/scripting/LuauVM.h"

#include <cstdlib>
#include <fstream>
#include <iostream>

#include "lua.h"
#include "lualib.h"
#include "luacode.h"

namespace RobloxPlatform::Scripting {

namespace {

// Pimpl state: the lua_State plus the current print sink (read per print()).
struct ImplState {
    lua_State* L = nullptr;
    LuauVM::PrintSink sink;
};

} // namespace

// LuauVM::Impl is this file-local state (helpers below name ImplState only).
struct LuauVM::Impl : ImplState {};

namespace {

// lua_newstate allocator: plain realloc/free (nsize==0 frees).
void* luauAlloc(void*, void* ptr, size_t, size_t nsize) {
    if (nsize == 0) {
        std::free(ptr);
        return nullptr;
    }
    return std::realloc(ptr, nsize);
}

// Empty-sink target: one flushed stdout line per print().
void defaultPrintSink(const std::string& line) {
    std::cout << line << '\n';
    std::cout.flush();
}

// print() override (upvalue 1 = Impl*): tab-joined args, one sink call, no newline.
int printCapture(lua_State* L) {
    auto* impl = static_cast<ImplState*>(lua_touserdata(L, lua_upvalueindex(1)));
    std::string line;
    const int n = lua_gettop(L);
    for (int i = 1; i <= n; ++i) {
        size_t len = 0;
        const char* s = luaL_tolstring(L, i, &len); // pushes result above the args
        if (i > 1)
            line += '\t';
        line.append(s, len);
        lua_pop(L, 1); // pop the tolstring result, args keep their indices
    }
    if (impl && impl->sink)
        impl->sink(line);
    else
        defaultPrintSink(line);
    return 0;
}

// Installs printCapture as the global print, overriding base-lib print.
void installPrintCapture(lua_State* L, ImplState* impl) {
    lua_pushlightuserdata(L, impl);
    lua_pushcclosure(L, &printCapture, "print", 1);
    lua_setglobal(L, "print");
}

// Copies the stack-top error object (tolerates non-string errors).
std::string copyTopAsError(lua_State* L) {
    size_t len = 0;
    const char* s = luaL_tolstring(L, -1, &len);
    return std::string(s, len);
}

// Compiles+runs source as chunkName; caller has already checked the VM is open.
bool compileAndRun(lua_State* L, const std::string& source, const char* chunkName, std::string* error) {
    auto failWith = [error](std::string message) {
        if (error)
            *error = std::move(message);
        return false;
    };
    // Luau has no luaL_loadstring: compile source to bytecode, then luau_load.
    lua_CompileOptions options{};
    options.optimizationLevel = 1;
    options.debugLevel = 1;
    size_t bytecodeSize = 0;
    char* bytecode = luau_compile(source.data(), source.size(), &options, &bytecodeSize);
    if (!bytecode)
        return failWith("LuauVM: luau_compile returned null");
    const int loadStatus = luau_load(L, chunkName, bytecode, bytecodeSize, 0); // 0 = global env
    std::free(bytecode); // luau_load consumed/copied the bytecode; safe to free now
    if (loadStatus != LUA_OK) { // includes syntax errors encoded by the compiler
        const std::string message = copyTopAsError(L);
        lua_settop(L, 0);
        return failWith(message);
    }
    const int callStatus = lua_pcall(L, 0, LUA_MULTRET, 0);
    if (callStatus != LUA_OK) {
        const std::string message = copyTopAsError(L);
        lua_settop(L, 0); // unwind to a clean stack so the VM stays usable
        return failWith(message);
    }
    lua_settop(L, 0); // discard any chunk return values
    return true;
}

} // namespace

LuauVM::LuauVM(PrintSink sink) : impl_(std::make_unique<Impl>()) {
    impl_->sink = sink ? std::move(sink) : PrintSink{&defaultPrintSink};
    impl_->L = lua_newstate(&luauAlloc, nullptr);
    if (!impl_->L)
        return;
    // Open ONLY base/math/string/table (never luaL_openlibs).
    luaopen_base(impl_->L);
    luaopen_math(impl_->L);
    luaopen_string(impl_->L);
    luaopen_table(impl_->L);
    lua_settop(impl_->L, 0); // drop any library tables left on the stack
    installPrintCapture(impl_->L, impl_.get());
}

LuauVM::~LuauVM() {
    close();
}

LuauVM::LuauVM(LuauVM&&) noexcept = default;
LuauVM& LuauVM::operator=(LuauVM&&) noexcept = default;

bool LuauVM::runString(const std::string& source, std::string* error) {
    if (!impl_ || !impl_->L) {
        if (error)
            *error = "LuauVM is closed";
        return false;
    }
    return compileAndRun(impl_->L, source, "=LuauVM", error);
}

bool LuauVM::runFile(const std::string& pathUtf8, std::string* error) {
    auto failWith = [error](std::string message) {
        if (error)
            *error = std::move(message);
        return false;
    };
    if (!impl_ || !impl_->L)
        return failWith("LuauVM is closed");
    // Seam: direct ifstream read (binary, no AssetResolver dep); resolver plugs in above.
    if (pathUtf8.empty())
        return failWith("LuauVM::runFile: empty path");
    std::ifstream in(pathUtf8, std::ios::binary);
    if (!in)
        return failWith("LuauVM::runFile: cannot open file '" + pathUtf8 + "'");
    in.seekg(0, std::ios::end);
    const std::streampos endPos = in.tellg();
    if (endPos < 0)
        return failWith("LuauVM::runFile: cannot read file '" + pathUtf8 + "'");
    const size_t size = static_cast<size_t>(endPos);
    if (size == 0)
        return failWith("LuauVM::runFile: empty file '" + pathUtf8 + "'");
    in.seekg(0, std::ios::beg);
    std::string source(size, '\0');
    if (!in.read(source.data(), static_cast<std::streamsize>(size)))
        return failWith("LuauVM::runFile: failed reading file '" + pathUtf8 + "'");
    const std::string chunkName = "@" + pathUtf8; // '@' chunkname: errors cite path:line
    return compileAndRun(impl_->L, source, chunkName.c_str(), error);
}

void LuauVM::setPrintSink(PrintSink sink) {
    if (impl_)
        impl_->sink = sink ? std::move(sink) : PrintSink{&defaultPrintSink};
}

void LuauVM::close() noexcept {
    if (!impl_ || !impl_->L)
        return;
    lua_close(impl_->L); // sink stays alive through teardown (__gc may print)
    impl_->L = nullptr;
    impl_->sink = nullptr;
}

bool LuauVM::isOpen() const noexcept {
    return impl_ && impl_->L != nullptr;
}

lua_State* LuauVM::nativeHandle() const noexcept {
    return impl_ ? impl_->L : nullptr;
}

} // namespace RobloxPlatform::Scripting
