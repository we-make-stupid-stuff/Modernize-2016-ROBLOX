cmake_minimum_required(VERSION 3.24)

# Library-only project, normally consumed via add_subdirectory(../RobloxPlatform)
# from each app (folder-architecture.md 3.1/3.4). Also builds standalone
# (project(RobloxPlatform)); test targets are guarded below.
project(RobloxPlatform LANGUAGES CXX)

# Root superproject includes us once via the first app; later apps reuse targets.
get_property(_roblox_platform_included GLOBAL PROPERTY ROBLOX_PLATFORM_INCLUDED)
if(_roblox_platform_included)
    return()
endif()
set_property(GLOBAL PROPERTY ROBLOX_PLATFORM_INCLUDED TRUE)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/RobloxOptions.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Warnings.cmake)

# ---------------------------------------------------------------------------
# Renderer backend selection probes (folder-architecture.md 3.3)
# Wave-0 skeleton: both backend targets are declared unconditionally as
# empty stubs so every app configures against the full target graph. The
# loud-fail contract still holds: `vulkan` without the SDK is a configure
# error, and explicit `gl` without the vendored glad drop is a configure
# error. `auto` warns and continues (GL-only result when the SDK is absent).
# ---------------------------------------------------------------------------
set(_roblox_glad_c "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/glad/glad.c")
set(_roblox_glad_h "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/glad/include/glad/glad.h")
set(_roblox_have_glad FALSE)
if(EXISTS "${_roblox_glad_c}" AND EXISTS "${_roblox_glad_h}")
    set(_roblox_have_glad TRUE)
endif()

set(_roblox_have_vulkan FALSE)
if("${ROBLOX_RENDERER}" STREQUAL "vulkan")
    find_package(Vulkan REQUIRED)
    if(CMAKE_SIZEOF_VOID_P EQUAL 4 AND NOT EXISTS "$ENV{VULKAN_SDK}/Lib32/vulkan-1.lib")
        message(FATAL_ERROR "ROBLOX_RENDERER=vulkan on Win32 needs $ENV{VULKAN_SDK}/Lib32/vulkan-1.lib (absent in this SDK install). Use ROBLOX_RENDERER=gl or auto.")
    endif()
    set(_roblox_have_vulkan TRUE)
elseif("${ROBLOX_RENDERER}" STREQUAL "gl")
    if(NOT _roblox_have_glad)
        message(FATAL_ERROR
            "ROBLOX_RENDERER=gl requires the vendored glad drop "
            "(third_party/glad/glad.c + third_party/glad/include/glad/glad.h), which is absent. "
            "Land the pinned glad drop with a PROVENANCE.md per "
            "folder-architecture.md section 2.6, or configure with "
            "-DROBLOX_RENDERER=auto or vulkan.")
    endif()
else() # auto
    find_package(Vulkan)
    if(Vulkan_FOUND AND CMAKE_SIZEOF_VOID_P EQUAL 4 AND NOT EXISTS "$ENV{VULKAN_SDK}/Lib32/vulkan-1.lib")
        message(WARNING "Win32 tree: no Lib32/vulkan-1.lib in Vulkan SDK; Vulkan backend disabled (GL only).")
        set(Vulkan_FOUND FALSE)
    endif()
    if(Vulkan_FOUND)
        set(_roblox_have_vulkan TRUE)
    else()
        message(WARNING
            "Vulkan SDK not found; ROBLOX_RENDERER=auto falls back to a GL-only "
            "skeleton build. Install the Vulkan SDK or configure with "
            "-DROBLOX_RENDERER=vulkan to fail loud instead.")
    endif()
    if(NOT _roblox_have_glad)
        message(WARNING
            "Vendored glad drop not found under third_party/glad/; the GL "
            "backend stays an empty skeleton stub until that drop lands "
            "(folder-architecture.md section 2.6). Explicit "
            "-DROBLOX_RENDERER=gl fails loud on this.")
    endif()
endif()

if(_roblox_have_vulkan)
    set(ROBLOX_BUILD_VULKAN ON CACHE BOOL "Derived: compile the Vulkan backend" FORCE)
endif()

# ---------------------------------------------------------------------------
# Targets (folder-architecture.md 3.2) - Wave-0 stubs only: one placeholder
# TU (single comment line) per STATIC target, no logic.
# ---------------------------------------------------------------------------

# Core: math/string/log-sink (src/core, include/RobloxPlatform/core)
add_library(RobloxPlatformCore STATIC src/core/Core.cpp src/core/Log.cpp src/core/LightingMath.cpp)
add_library(RobloxPlatform::Core ALIAS RobloxPlatformCore)
target_compile_features(RobloxPlatformCore PUBLIC cxx_std_17)
target_include_directories(RobloxPlatformCore PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
roblox_apply_warnings(RobloxPlatformCore)

# PlatformOS: win32|generic (src/platform), links Core
add_library(RobloxPlatformPlatformOS STATIC src/platform/PlatformOS.cpp)
add_library(RobloxPlatform::PlatformOS ALIAS RobloxPlatformPlatformOS)
target_compile_features(RobloxPlatformPlatformOS PUBLIC cxx_std_17)
target_include_directories(RobloxPlatformPlatformOS PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(RobloxPlatformPlatformOS PUBLIC RobloxPlatform::Core)
roblox_apply_warnings(RobloxPlatformPlatformOS)

# --- NORA CLAIM #2: PlatformOS backend TUs (exactly ONE set per build:
#     win32 and generic define the same Window/Time symbols) ---
if(WIN32)
    target_sources(RobloxPlatformPlatformOS PRIVATE
        src/platform/win32/WindowWin32.cpp
        src/platform/win32/TimeWin32.cpp)
    target_link_libraries(RobloxPlatformPlatformOS PRIVATE user32 gdi32)
else()
    target_sources(RobloxPlatformPlatformOS PRIVATE
        src/platform/generic/WindowGeneric.cpp
        src/platform/generic/TimeGeneric.cpp
        src/platform/generic/PlatformGeneric.cpp)
endif()

# Renderer: backend-neutral public-headers contract (INTERFACE, per 3.2)
add_library(RobloxPlatformRenderer INTERFACE)
add_library(RobloxPlatform::Renderer ALIAS RobloxPlatformRenderer)
target_compile_features(RobloxPlatformRenderer INTERFACE cxx_std_17)
target_include_directories(RobloxPlatformRenderer INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

# RendererVulkan: src/renderer/vulkan stub; links Vulkan::Vulkan when the SDK is in play
add_library(RobloxPlatformRendererVulkan STATIC src/renderer/vulkan/VulkanRenderer.cpp)
# Parse-only: headers available even when the loader lib is not linked (Win32/no-Lib32 trees).
if(EXISTS "$ENV{VULKAN_SDK}/Include/vulkan/vulkan.h")
    target_include_directories(RobloxPlatformRendererVulkan PRIVATE "$ENV{VULKAN_SDK}/Include")
endif()
target_sources(RobloxPlatformRendererVulkan PRIVATE src/renderer/vulkan/VulkanSwapchain.cpp)
target_sources(RobloxPlatformRendererVulkan PRIVATE src/renderer/vulkan/VulkanCube.cpp)
target_sources(RobloxPlatformRendererVulkan PRIVATE src/renderer/vulkan/VulkanSky.cpp)
target_sources(RobloxPlatformRendererVulkan PRIVATE src/renderer/vulkan/VulkanLighting.cpp)
target_sources(RobloxPlatformRendererVulkan PRIVATE src/renderer/vulkan/VulkanShadow.cpp)
target_sources(RobloxPlatformRendererVulkan PRIVATE src/renderer/vulkan/VulkanMaterials.cpp)
target_sources(RobloxPlatformRendererVulkan PRIVATE src/renderer/vulkan/VulkanShapes.cpp)
add_library(RobloxPlatform::RendererVulkan ALIAS RobloxPlatformRendererVulkan)
target_compile_features(RobloxPlatformRendererVulkan PUBLIC cxx_std_17)
target_include_directories(RobloxPlatformRendererVulkan PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(RobloxPlatformRendererVulkan PUBLIC RobloxPlatform::Renderer)
if(_roblox_have_vulkan AND TARGET Vulkan::Vulkan)
    target_link_libraries(RobloxPlatformRendererVulkan PUBLIC Vulkan::Vulkan)
    target_link_libraries(RobloxPlatformRendererVulkan PUBLIC RobloxPlatform::Runtime)
    target_link_libraries(RobloxPlatformRendererVulkan PUBLIC RobloxPlatform::Core)
endif()
roblox_apply_warnings(RobloxPlatformRendererVulkan)

# RendererGL: src/renderer/gl stub; glad.c joins when the vendored drop lands (2.6)
add_library(RobloxPlatformRendererGL STATIC src/renderer/gl/RendererGL.cpp)
if(_roblox_have_glad)
    enable_language(C)  # project() is CXX-only; glad.c is C
    target_sources(RobloxPlatformRendererGL PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/glad/glad.c
        src/renderer/gl/GLRenderer.cpp)
    target_include_directories(RobloxPlatformRendererGL PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/glad/include)
    if(WIN32)
        target_link_libraries(RobloxPlatformRendererGL PRIVATE opengl32)
        target_link_libraries(RobloxPlatformRendererGL PUBLIC RobloxPlatform::Runtime)
        target_link_libraries(RobloxPlatformRendererGL PRIVATE gdiplus)
        target_link_libraries(RobloxPlatformRendererGL PUBLIC RobloxPlatform::Core)
    endif()
endif()
add_library(RobloxPlatform::RendererGL ALIAS RobloxPlatformRendererGL)
target_compile_features(RobloxPlatformRendererGL PUBLIC cxx_std_17)
target_include_directories(RobloxPlatformRendererGL PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(RobloxPlatformRendererGL PUBLIC RobloxPlatform::Renderer)
roblox_apply_warnings(RobloxPlatformRendererGL)

# Assets: ContentProvider, pack reader (src/assets), links Core + PlatformOS
add_library(RobloxPlatformAssets STATIC src/assets/Assets.cpp src/assets/AssetResolver.cpp src/assets/TextureLoader.cpp)
target_link_libraries(RobloxPlatformAssets PRIVATE gdiplus)
add_library(RobloxPlatform::Assets ALIAS RobloxPlatformAssets)
target_compile_features(RobloxPlatformAssets PUBLIC cxx_std_17)
target_include_directories(RobloxPlatformAssets PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(RobloxPlatformAssets PUBLIC RobloxPlatform::Core RobloxPlatform::PlatformOS)
roblox_apply_warnings(RobloxPlatformAssets)

# Scripting: Luau VM embed (Ines wave-3, pinned 0.750), links Core
include(FetchContent)
set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    luau
    GIT_REPOSITORY https://github.com/luau-lang/luau.git
    GIT_TAG 0.750 # commit d87dca357ec377579c12e68651356f7d08fbedfb
)
FetchContent_MakeAvailable(luau)
add_library(RobloxPlatformScripting STATIC src/scripting/LuauVM.cpp)
target_link_libraries(RobloxPlatformScripting PUBLIC Luau.VM Luau.Compiler)
target_sources(RobloxPlatformScripting PRIVATE src/scripting/LuauBindings.cpp)
target_link_libraries(RobloxPlatformScripting PUBLIC RobloxPlatform::Runtime)
add_library(RobloxPlatform::Scripting ALIAS RobloxPlatformScripting)
target_compile_features(RobloxPlatformScripting PUBLIC cxx_std_17)
target_include_directories(RobloxPlatformScripting PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(RobloxPlatformScripting PUBLIC RobloxPlatform::Core)
roblox_apply_warnings(RobloxPlatformScripting)

# UI: Sui core, painter-independent (src/ui/sui), links Core
add_library(RobloxPlatformUI STATIC
    src/ui/sui/UI.cpp
    src/ui/sui/SuiValue.cpp
    src/ui/sui/SuiDocument.cpp
    src/ui/sui/SuiLayout.cpp
    src/ui/sui/SuiRuntime.cpp
    src/ui/sui/SuiWidgets.cpp)
add_library(RobloxPlatform::UI ALIAS RobloxPlatformUI)
target_compile_features(RobloxPlatformUI PUBLIC cxx_std_17)
target_include_directories(RobloxPlatformUI PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(RobloxPlatformUI PUBLIC RobloxPlatform::Core)
roblox_apply_warnings(RobloxPlatformUI)

# UIQt: Sui Qt painter adapter (src/ui/suiqt), Studio-only consumer (3.4).
# Wave-0 stub: empty STATIC target with NO Qt dependency so every app
# (Player/RCC included) configures today. The port wave replaces this with
# the real target + the Qt6::Gui guard from folder-architecture.md 3.4.
add_library(RobloxPlatformUIQt STATIC src/ui/suiqt/UIQt.cpp)
# Qt4.8.5 painter slice (Jude #43): x86-only libs; x64 trees keep stub + warn.
if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(ROBLOX_QT4_ROOT "C:/Users/root/Documents/-- Projects --/Hm/ROBLOX2016/Library/Qt" CACHE PATH "Vendored old-tree Qt 4.8.5 (Win32, VS2019 v142)")
    target_sources(RobloxPlatformUIQt PRIVATE src/ui/suiqt/SuiPainterQt.cpp)
    target_include_directories(RobloxPlatformUIQt PRIVATE
        "${ROBLOX_QT4_ROOT}/include/QtCore"
        "${ROBLOX_QT4_ROOT}/include/QtGui"
        "${ROBLOX_QT4_ROOT}/include")
    target_compile_definitions(RobloxPlatformUIQt PRIVATE
        WIN32 QT_THREAD_SUPPORT QT_NO_KEYWORDS QT_DLL QT_GUI_LIB QT_CORE_LIB
        $<$<CONFIG:Debug>:_DEBUG>)
    target_link_libraries(RobloxPlatformUIQt PRIVATE
        "$<IF:$<CONFIG:Debug>,${ROBLOX_QT4_ROOT}/lib/QtGuid4.lib,${ROBLOX_QT4_ROOT}/lib/QtGui4.lib>"
        "$<IF:$<CONFIG:Debug>,${ROBLOX_QT4_ROOT}/lib/QtCored4.lib,${ROBLOX_QT4_ROOT}/lib/QtCore4.lib>"
        user32 gdi32 advapi32 shell32 ole32 oleaut32 imm32 winmm ws2_32)
else()
    message(WARNING "RobloxPlatform::UIQt Qt4.8.5 painter is Win32-only; x64 build keeps stub (Qt6 migration later).")
endif()
add_library(RobloxPlatform::UIQt ALIAS RobloxPlatformUIQt)
target_compile_features(RobloxPlatformUIQt PUBLIC cxx_std_17)
target_include_directories(RobloxPlatformUIQt PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(RobloxPlatformUIQt PUBLIC RobloxPlatform::UI)
roblox_apply_warnings(RobloxPlatformUIQt)

# UIWin: Sui Win32 GDI painter (src/ui/suiwin), Win32 consumers only (Player CoreGui).
if(WIN32)
    add_library(RobloxPlatformUIWin STATIC src/ui/suiwin/SuiPainterWin32.cpp)
    add_library(RobloxPlatform::UIWin ALIAS RobloxPlatformUIWin)
    target_compile_features(RobloxPlatformUIWin PUBLIC cxx_std_17)
    target_include_directories(RobloxPlatformUIWin PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
    target_link_libraries(RobloxPlatformUIWin PUBLIC RobloxPlatform::UI PRIVATE gdi32 gdiplus user32)
    roblox_apply_warnings(RobloxPlatformUIWin)
endif()

# Runtime: ported engine runtime (src/runtime). Wave-0 stub.
add_library(RobloxPlatformRuntime STATIC src/runtime/Runtime.cpp src/runtime/DataModel.cpp src/runtime/RbxlReader.cpp src/runtime/Character.cpp)
add_library(RobloxPlatform::Runtime ALIAS RobloxPlatformRuntime)
target_compile_features(RobloxPlatformRuntime PUBLIC cxx_std_17)
target_include_directories(RobloxPlatformRuntime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(RobloxPlatformRuntime PUBLIC
    RobloxPlatform::Core
    RobloxPlatform::PlatformOS
    RobloxPlatform::Renderer
    RobloxPlatform::Assets
    RobloxPlatform::Scripting
    RobloxPlatform::UI)
if("${ROBLOX_RENDERER}" STREQUAL "vulkan")
    target_link_libraries(RobloxPlatformRuntime PUBLIC RobloxPlatform::RendererVulkan)
elseif("${ROBLOX_RENDERER}" STREQUAL "gl")
    target_link_libraries(RobloxPlatformRuntime PUBLIC RobloxPlatform::RendererGL)
else()
    target_link_libraries(RobloxPlatformRuntime PUBLIC
        RobloxPlatform::RendererVulkan RobloxPlatform::RendererGL)
endif()
roblox_apply_warnings(RobloxPlatformRuntime)

# Standalone Platform tests only (folder-architecture.md 3.1).
if(ROBLOX_BUILD_TESTS AND CMAKE_PROJECT_NAME STREQUAL PROJECT_NAME)
    enable_testing()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
        add_subdirectory(tests)
    endif()
endif()
