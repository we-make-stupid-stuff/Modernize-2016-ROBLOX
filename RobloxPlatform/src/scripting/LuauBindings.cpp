// ================================
// 	ROBLOX ENGINE REWRITE
//
//	LuauBindings.cpp - game/Instance/Color3 userdata over Runtime::DataModel.
//
//	TODOS: GetChildren/GetDescendants, events, reflection (later waves).
// ================================

#include "RobloxPlatform/scripting/LuauBindings.h"

#include <cstddef>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <utility>

#include "lua.h"
#include "lualib.h"

namespace RobloxPlatform::Scripting {

namespace {

using Runtime::Color3;
using Runtime::DataModel;
using Runtime::Instance;
using Runtime::Vec3;

constexpr const char* kInstanceMt = "RobloxPlatform.Instance";

constexpr const char* kGameMt = "RobloxPlatform.Game";

constexpr const char* kColor3Mt = "RobloxPlatform.Color3";

constexpr int kInstanceTag = 1;

struct BindingRegistry {
    DataModel* game = nullptr;
    std::unordered_map<Instance*, std::unique_ptr<Instance>> owned;
    Instance* cachedInstance = nullptr;
    int cachedRef = LUA_NOREF;
};

struct InstanceBox {
    Instance* instance = nullptr;
    BindingRegistry* registry = nullptr;
};

struct GameBox {
    DataModel* game = nullptr;
    BindingRegistry* registry = nullptr;
};

struct Color3Box {
    float r = 0.5f;
    float g = 0.5f;
    float b = 0.5f;
};

// Shared release: erases the registry entry if present, so parented/non-owning boxes are no-ops.
void releaseOwned(InstanceBox* box) {
    if (box && box->registry && box->instance)
        box->registry->owned.erase(box->instance);
}

// Luau per-tag userdata destructor is the real release path (Luau has no __gc metamethod); it must not call Lua APIs.
void instanceDtor(lua_State*, void* ud) {
    releaseOwned(static_cast<InstanceBox*>(ud));
}

// __gc parity mirror of the destructor erase above; Luau itself releases via instanceDtor, never via __gc.
int instanceGc(lua_State* L) {
    releaseOwned(static_cast<InstanceBox*>(luaL_checkudata(L, 1, kInstanceMt)));
    return 0;
}

InstanceBox* checkInstanceBox(lua_State* L, int idx) {
    return static_cast<InstanceBox*>(luaL_checkudata(L, idx, kInstanceMt));
}

GameBox* checkGameBox(lua_State* L, int idx) {
    return static_cast<GameBox*>(luaL_checkudata(L, idx, kGameMt));
}

Color3Box* checkColorBox(lua_State* L, int idx) {
    return static_cast<Color3Box*>(luaL_checkudata(L, idx, kColor3Mt));
}

// Non-error Instance test for Parent assignment; the type check guards lua_touserdata matching light userdata.
bool testInstanceBox(lua_State* L, int idx, InstanceBox** out) {
    if (lua_type(L, idx) != LUA_TUSERDATA)
        return false;
    void* p = lua_touserdata(L, idx);
    if (!p || !lua_getmetatable(L, idx))
        return false;
    lua_getfield(L, LUA_REGISTRYINDEX, kInstanceMt);
    const bool match = lua_rawequal(L, -1, -2) != 0;
    lua_pop(L, 2);
    if (match && out)
        *out = static_cast<InstanceBox*>(p);
    return match;
}

// Pops the named metatable onto the userdata currently on top of the stack.
void setNamedMetatable(lua_State* L, const char* name) {
    luaL_getmetatable(L, name);
    lua_setmetatable(L, -2);
}

// Pushes a Luau vector (Size/Position marshalling; the w component is reading-side ignored).
void pushVector3(lua_State* L, const Vec3& v) {
#if LUA_VECTOR_SIZE == 4
    lua_pushvector(L, v.x, v.y, v.z, 0.0f);
#else
    lua_pushvector(L, v.x, v.y, v.z);
#endif
}

// Reads a Luau vector arg or errors naming the property being assigned.
Vec3 readVector3(lua_State* L, int idx, const char* prop) {
    if (!lua_isvector(L, idx))
        luaL_error(L, "%s: expected a vector value (vector.create(x, y, z))", prop);
    const LUA_VECTOR_TYPE* v = luaL_checkvector(L, idx);
    return {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2])};
}

// Pushes a non-owning Instance wrapper, reusing one registry-pinned userdata per raw pointer for stable identity.
void pushInstanceWrapper(lua_State* L, BindingRegistry* reg, Instance* inst) {
    if (reg && reg->cachedInstance == inst && reg->cachedRef != LUA_NOREF) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, reg->cachedRef);
        return;
    }
    if (reg && reg->cachedRef != LUA_NOREF) {
        lua_unref(L, reg->cachedRef);
        reg->cachedRef = LUA_NOREF;
        reg->cachedInstance = nullptr;
    }
    auto* box = static_cast<InstanceBox*>(lua_newuserdatatagged(L, sizeof(InstanceBox), kInstanceTag));
    *box = InstanceBox{inst, reg};
    setNamedMetatable(L, kInstanceMt);
    if (reg) {
        reg->cachedRef = lua_ref(L, -1);
        reg->cachedInstance = inst;
    }
}

// Pushes an owning-copy Color3 userdata (mutating the copy never writes back until reassigned to .Color).
void pushColor3(lua_State* L, const Color3& c) {
    auto* box = static_cast<Color3Box*>(lua_newuserdata(L, sizeof(Color3Box)));
    *box = Color3Box{c.r, c.g, c.b};
    setNamedMetatable(L, kColor3Mt);
}

int instanceIndex(lua_State* L) {
    InstanceBox* box = checkInstanceBox(L, 1);
    const char* key = luaL_checkstring(L, 2);
    Instance* inst = box->instance;
    if (std::strcmp(key, "Name") == 0) {
        lua_pushstring(L, inst->name().c_str());
        return 1;
    }
    if (std::strcmp(key, "ClassName") == 0) {
        lua_pushstring(L, inst->className().c_str());
        return 1;
    }
    if (std::strcmp(key, "Size") == 0) {
        pushVector3(L, inst->partSize());
        return 1;
    }
    if (std::strcmp(key, "Color") == 0) {
        pushColor3(L, inst->partColor());
        return 1;
    }
    if (std::strcmp(key, "Position") == 0) {
        pushVector3(L, inst->partCFrame().position);
        return 1;
    }
    if (std::strcmp(key, "Parent") == 0) {
        if (!inst->parent())
            lua_pushnil(L);
        else
            pushInstanceWrapper(L, box->registry, inst->parent());
        return 1;
    }
    luaL_error(L, "Instance.%s: unknown property (supported: Name, ClassName, Size, Color, Position, Parent)", key);
}

int instanceNewIndex(lua_State* L) {
    InstanceBox* box = checkInstanceBox(L, 1);
    const char* key = luaL_checkstring(L, 2);
    Instance* inst = box->instance;
    if (std::strcmp(key, "Name") == 0) {
        inst->setName(luaL_checkstring(L, 3));
        return 0;
    }
    if (std::strcmp(key, "ClassName") == 0) {
        luaL_error(L, "Instance.ClassName: read-only property");
    }
    if (std::strcmp(key, "Size") == 0) {
        inst->setProperty("Size", readVector3(L, 3, "Instance.Size"));
        return 0;
    }
    if (std::strcmp(key, "Color") == 0) {
        Color3Box* c = checkColorBox(L, 3);
        inst->setProperty("Color", Color3{c->r, c->g, c->b});
        return 0;
    }
    if (std::strcmp(key, "Position") == 0) {
        Runtime::CFrame cf = inst->partCFrame();
        cf.position = readVector3(L, 3, "Instance.Position");
        inst->setProperty("CFrame", cf);
        return 0;
    }
    if (std::strcmp(key, "Parent") == 0) {
        if (lua_isnil(L, 3)) {
            if (inst->parent()) {
                luaL_error(L, "Instance.Parent: cannot detach (Parent=nil is unsupported once parented; DataModel has no removeChild)");
            }
            return 0;
        }
        InstanceBox* parentBox = nullptr;
        if (!testInstanceBox(L, 3, &parentBox)) {
            luaL_error(L, "Instance.Parent: expected Workspace userdata or nil");
        }
        Instance* parent = parentBox ? parentBox->instance : nullptr;
        if (!parent || parent->className() != "Workspace") {
            luaL_error(L, "Instance.Parent: only a Workspace parent is supported in this subset");
        }
        if (inst->parent() == parent)
            return 0;
        if (inst->parent()) {
            luaL_error(L, "Instance.Parent: already parented (detach is unsupported in this subset)");
        }
        if (!box->registry) {
            luaL_error(L, "Instance.Parent: instance has no binding registry (non-owning wrappers cannot be parented)");
        }
        auto it = box->registry->owned.find(inst);
        if (it == box->registry->owned.end()) {
            luaL_error(L, "Instance.Parent: instance is not a registry-owned Part (non-owning wrappers cannot be parented)");
        }
        std::unique_ptr<Instance> child = std::move(it->second);
        box->registry->owned.erase(it);
        parent->addChild(std::move(child));
        return 0;
    }
    luaL_error(L, "Instance.%s: unknown property (supported: Name, ClassName, Size, Color, Position, Parent)", key);
}

int gameIndex(lua_State* L) {
    GameBox* box = checkGameBox(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (std::strcmp(key, "Name") == 0) {
        lua_pushstring(L, "game");
        return 1;
    }
    if (std::strcmp(key, "Workspace") == 0) {
        Instance* ws = box->game ? box->game->workspace() : nullptr;
        if (!ws) {
            luaL_error(L, "game.Workspace: DataModel has no Workspace child (bindings never create one)");
        }
        pushInstanceWrapper(L, box->registry, ws);
        return 1;
    }
    luaL_error(L, "game.%s: unknown property (supported: Name, Workspace)", key);
}

int gameNewIndex(lua_State* L) {
    (void)checkGameBox(L, 1);
    const char* key = luaL_checkstring(L, 2);
    luaL_error(L, "game.%s: read-only in this subset (game is a non-owning DataModel wrapper)", key);
}

int colorIndex(lua_State* L) {
    Color3Box* box = checkColorBox(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (std::strcmp(key, "R") == 0) {
        lua_pushnumber(L, box->r);
        return 1;
    }
    if (std::strcmp(key, "G") == 0) {
        lua_pushnumber(L, box->g);
        return 1;
    }
    if (std::strcmp(key, "B") == 0) {
        lua_pushnumber(L, box->b);
        return 1;
    }
    luaL_error(L, "Color3.%s: unknown field (supported: R, G, B)", key);
}

int colorNewIndex(lua_State* L) {
    Color3Box* box = checkColorBox(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (std::strcmp(key, "R") == 0) {
        box->r = static_cast<float>(luaL_checknumber(L, 3));
        return 0;
    }
    if (std::strcmp(key, "G") == 0) {
        box->g = static_cast<float>(luaL_checknumber(L, 3));
        return 0;
    }
    if (std::strcmp(key, "B") == 0) {
        box->b = static_cast<float>(luaL_checknumber(L, 3));
        return 0;
    }
    luaL_error(L, "Color3.%s: unknown field (supported: R, G, B)", key);
}

int colorNew(lua_State* L) {
    auto* box = static_cast<Color3Box*>(lua_newuserdata(L, sizeof(Color3Box)));
    box->r = static_cast<float>(luaL_checknumber(L, 1));
    box->g = static_cast<float>(luaL_checknumber(L, 2));
    box->b = static_cast<float>(luaL_checknumber(L, 3));
    setNamedMetatable(L, kColor3Mt);
    return 1;
}

// Instance.new closure (upvalue 1 = BindingRegistry*): only "Part" is known in this subset.
int instanceNew(lua_State* L) {
    auto* reg = static_cast<BindingRegistry*>(lua_touserdata(L, lua_upvalueindex(1)));
    const char* className = luaL_checkstring(L, 1);
    if (std::strcmp(className, "Part") != 0) {
        luaL_error(L, "Instance.new: unknown class '%s' (supported classes: Part)", className);
    }
    if (!reg) {
        luaL_error(L, "Instance.new: binding registry is missing");
    }
    std::unique_ptr<Instance> inst = Runtime::createInstance("Part");
    Instance* raw = inst.get();
    reg->owned.emplace(raw, std::move(inst));
    auto* box = static_cast<InstanceBox*>(lua_newuserdatatagged(L, sizeof(InstanceBox), kInstanceTag));
    *box = InstanceBox{raw, reg};
    setNamedMetatable(L, kInstanceMt);
    return 1;
}

// Sets one metatable field from a C function; the metatable stays on top of the stack.
void setMetaField(lua_State* L, const char* field, lua_CFunction fn, const char* debugName) {
    lua_pushcfunction(L, fn, debugName);
    lua_setfield(L, -2, field);
}

} // namespace

void installGameBindings(LuauVM& vm, Runtime::DataModel* game) {
    if (!game || !vm.isOpen())
        return;
    lua_State* L = vm.nativeHandle();
    if (!L)
        return;
    const int top0 = lua_gettop(L);
    // The registry is intentionally leaked per install (VM-lifetime); map entries release via userdata dtors.
    auto* reg = new BindingRegistry();
    reg->game = game;
    lua_getglobal(L, "vector");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        luaopen_vector(L);
        lua_pop(L, 1);
    } else {
        lua_pop(L, 1);
    }
    lua_setuserdatadtor(L, kInstanceTag, &instanceDtor);
    luaL_newmetatable(L, kInstanceMt);
    setMetaField(L, "__index", &instanceIndex, "Instance.__index");
    setMetaField(L, "__newindex", &instanceNewIndex, "Instance.__newindex");
    setMetaField(L, "__gc", &instanceGc, "Instance.__gc");
    lua_pushstring(L, "Instance");
    lua_setfield(L, -2, "__type");
    lua_pop(L, 1);
    luaL_newmetatable(L, kGameMt);
    setMetaField(L, "__index", &gameIndex, "game.__index");
    setMetaField(L, "__newindex", &gameNewIndex, "game.__newindex");
    lua_pushstring(L, "DataModel");
    lua_setfield(L, -2, "__type");
    lua_pop(L, 1);
    luaL_newmetatable(L, kColor3Mt);
    setMetaField(L, "__index", &colorIndex, "Color3.__index");
    setMetaField(L, "__newindex", &colorNewIndex, "Color3.__newindex");
    lua_pushstring(L, "Color3");
    lua_setfield(L, -2, "__type");
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushlightuserdata(L, reg);
    lua_pushcclosure(L, &instanceNew, "Instance.new", 1);
    lua_setfield(L, -2, "new");
    lua_setglobal(L, "Instance");
    lua_newtable(L);
    lua_pushcfunction(L, &colorNew, "Color3.new");
    lua_setfield(L, -2, "new");
    lua_setglobal(L, "Color3");
    auto* gameBox = static_cast<GameBox*>(lua_newuserdata(L, sizeof(GameBox)));
    *gameBox = GameBox{game, reg};
    setNamedMetatable(L, kGameMt);
    lua_setglobal(L, "game");
    lua_settop(L, top0);
}

} // namespace RobloxPlatform::Scripting
