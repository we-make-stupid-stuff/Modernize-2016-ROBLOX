# RobloxOptions.cmake - shared ROBLOX_* cache options + validation.
# Included by all three app projects and by RobloxPlatform (folder-architecture.md 3.1/3.3).
include_guard(GLOBAL)

# --- Playground exclusion guard (folder-architecture.md 3.6) ---
# Configuring from inside the AI playground must fail immediately instead of
# silently producing a debug-twin build.
string(FIND "${CMAKE_CURRENT_SOURCE_DIR}" "AI Playground" _roblox_playground_idx)
if(_roblox_playground_idx GREATER_EQUAL 0)
    message(FATAL_ERROR
        "Refusing to configure inside the AI playground ('${CMAKE_CURRENT_SOURCE_DIR}'). "
        "Production projects live at the production root; see "
        "docs/architecture/folder-architecture.md sections 0 and 3.6.")
endif()

# --- Renderer backend selection (folder-architecture.md 3.3) ---
set(ROBLOX_RENDERER "auto" CACHE STRING "Renderer backend to compile: vulkan, gl, or auto (default)")
set_property(CACHE ROBLOX_RENDERER PROPERTY STRINGS vulkan gl auto)

if(NOT "${ROBLOX_RENDERER}" STREQUAL "vulkan"
   AND NOT "${ROBLOX_RENDERER}" STREQUAL "gl"
   AND NOT "${ROBLOX_RENDERER}" STREQUAL "auto")
    message(FATAL_ERROR
        "ROBLOX_RENDERER='${ROBLOX_RENDERER}' is invalid; expected one of: vulkan, gl, auto.")
endif()

# Derived backend flags (tentative for `auto`; RobloxPlatform refines the
# Vulkan side after its find_package(Vulkan) probe - see RobloxPlatform/CMakeLists.txt).
if("${ROBLOX_RENDERER}" STREQUAL "vulkan")
    set(ROBLOX_BUILD_VULKAN ON CACHE BOOL "Derived: compile the Vulkan backend" FORCE)
    set(ROBLOX_BUILD_GL OFF CACHE BOOL "Derived: compile the GL backend" FORCE)
elseif("${ROBLOX_RENDERER}" STREQUAL "gl")
    set(ROBLOX_BUILD_VULKAN OFF CACHE BOOL "Derived: compile the Vulkan backend" FORCE)
    set(ROBLOX_BUILD_GL ON CACHE BOOL "Derived: compile the GL backend" FORCE)
else()
    set(ROBLOX_BUILD_VULKAN ON CACHE BOOL "Derived: compile the Vulkan backend if the SDK is found" FORCE)
    set(ROBLOX_BUILD_GL ON CACHE BOOL "Derived: compile the GL backend" FORCE)
endif()

# --- Tests ---
option(ROBLOX_BUILD_TESTS "Build RobloxPlatform tests" OFF)
option(ROBLOX_BUILD_SHADER_COMPILER "Build ShaderCompiler host tool (apps staging shaders)" ON)
