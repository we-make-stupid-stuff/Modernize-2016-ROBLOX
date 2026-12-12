// ================================
// 	ROBLOX ENGINE REWRITE
//
//	LuauBindings.h - Luau game/Instance bindings to Runtime::DataModel.
//
//	TODOS: GetChildren/GetDescendants, events, reflection (later waves).
// ================================
#pragma once

#include "RobloxPlatform/runtime/DataModel.h"
#include "RobloxPlatform/scripting/LuauVM.h"

namespace RobloxPlatform::Scripting {

// Installs globals game/Instance/Color3 and opens the Luau vector lib if absent.

void installGameBindings(LuauVM& vm, Runtime::DataModel* game);

// Lifetime: game is non-owning and the VM must not outlive it; close the VM before destroying the DataModel.

// Lifetime: call once per VM with an open VM and non-null game; otherwise this is a no-op.

} // namespace RobloxPlatform::Scripting
