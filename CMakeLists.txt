# ================================
# 	ROBLOX ENGINE REWRITE
#
#	CMakeLists.txt - root superproject for CLion (all apps in one tree).
#
#	TODOS: none.
# ================================
cmake_minimum_required(VERSION 3.24)
project(RobloxEngine LANGUAGES CXX)

# Per-app presets stay canonical for CLI builds (CMakePresets.json +
# <App>/CMakePresets.json shims). This root project exists so CLion can
# open the production root and build/run RobloxPlayer + RobloxStudio
# targets from one tree. Building both apps in one configure is slower
# than per-app presets; use presets for CI.
option(ROBLOX_BUILD_PLAYER "Build RobloxPlayer via root project" ON)
option(ROBLOX_BUILD_STUDIO "Build RobloxStudio via root project" ON)
option(ROBLOX_BUILD_RCC "Build RCCService via root project" ON)

if(ROBLOX_BUILD_PLAYER)
    add_subdirectory(RobloxPlayer)
endif()
if(ROBLOX_BUILD_STUDIO)
    add_subdirectory(RobloxStudio)
endif()
if(ROBLOX_BUILD_RCC)
    add_subdirectory(RCCService)
endif()
