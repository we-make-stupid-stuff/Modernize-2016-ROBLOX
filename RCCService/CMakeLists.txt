cmake_minimum_required(VERSION 3.24)
project(RCCService LANGUAGES CXX)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/RobloxOptions.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Warnings.cmake)

# Explicit binary dir: CMake requires one for an out-of-tree source dir
# (bare add_subdirectory(../RobloxPlatform) errors on CMake 4.2).
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../RobloxPlatform ${CMAKE_CURRENT_BINARY_DIR}/RobloxPlatform)

add_executable(RCCService src/main.cpp)
target_compile_features(RCCService PRIVATE cxx_std_17)
# RCC links Runtime headless; never Studio/Player/UIQt (folder-architecture.md 2.5).
target_link_libraries(RCCService PRIVATE RobloxPlatform::Runtime)
roblox_apply_warnings(RCCService)
