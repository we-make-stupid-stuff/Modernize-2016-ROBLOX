cmake_minimum_required(VERSION 3.24)
project(RobloxPlayer LANGUAGES CXX)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/RobloxOptions.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Warnings.cmake)

# Explicit binary dir: CMake requires one for an out-of-tree source dir
# (bare add_subdirectory(../RobloxPlatform) errors on CMake 4.2).
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../RobloxPlatform ${CMAKE_CURRENT_BINARY_DIR}/RobloxPlatform)

add_executable(RobloxPlayer src/main.cpp src/app/PlayerApp.cpp src/camera/PlayerCamera.cpp src/place/PlaceSession.cpp src/gui/CoreGui.cpp)
target_include_directories(RobloxPlayer PRIVATE src)
# Test-mode flags (--selftest etc.) exist only in Debug builds.
target_compile_definitions(RobloxPlayer PRIVATE $<$<CONFIG:Debug>:ROBLOX_TEST_MODES=1>)
target_compile_features(RobloxPlayer PRIVATE cxx_std_17)
# Player links Runtime only - never Qt, never UIQt (folder-architecture.md 2.4).
target_link_libraries(RobloxPlayer PRIVATE RobloxPlatform::Runtime RobloxPlatform::PlatformOS RobloxPlatform::Assets RobloxPlatform::RendererVulkan RobloxPlatform::UIWin)
roblox_apply_warnings(RobloxPlayer)

if(ROBLOX_BUILD_SHADER_COMPILER AND NOT TARGET ShaderCompiler)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../tools ${CMAKE_CURRENT_BINARY_DIR}/tools)
endif()
