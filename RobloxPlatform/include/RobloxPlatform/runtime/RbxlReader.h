// ================================
// 	ROBLOX ENGINE REWRITE
//
//	RbxlReader.h - binary .rbxl place loader (subset).
//
//	TODOS: reflection types, resolved refs, terrain/mesh payloads.
// ================================
#pragma once

#include "RobloxPlatform/runtime/DataModel.h"

#include <string>

namespace RobloxPlatform::Runtime {

// Loads a binary .rbxl file into a fresh DataModel (Workspace built from file).
InstancePtr loadPlaceRbxl(const std::string& pathUtf8, std::string* error = nullptr);

} // namespace RobloxPlatform::Runtime
