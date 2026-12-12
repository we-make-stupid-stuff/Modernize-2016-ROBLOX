cmake_minimum_required(VERSION 3.24)
project(RobloxStudio LANGUAGES CXX)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/RobloxOptions.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Warnings.cmake)

# Explicit binary dir: CMake requires one for an out-of-tree source dir
# (bare add_subdirectory(../RobloxPlatform) errors on CMake 4.2).
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../RobloxPlatform ${CMAKE_CURRENT_BINARY_DIR}/RobloxPlatform)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    # Real shell needs Qt4.8.5 (x86-only libs); x64 trees build the stub.
    message(WARNING "RobloxStudio x64: stub only (Qt4 painter is Win32). Use preset robloxstudio-msvc-win32-debug.")
    add_executable(RobloxStudio src/StudioStub.cpp)
    target_compile_features(RobloxStudio PRIVATE cxx_std_17)
    target_link_libraries(RobloxStudio PRIVATE RobloxPlatform::Runtime)
    roblox_apply_warnings(RobloxStudio)
else()
    add_executable(RobloxStudio
        src/main.cpp
        src/app/StudioApp.cpp
        src/viewport/StudioViewport.cpp
        src/camera/StudioCamera.cpp
        src/app/RibbonIcons.cpp
        src/app/StudioCommandBar.cpp
        src/app/StudioRibbon.cpp
        src/app/PlaySession.cpp
        src/panels/ToolboxPanel.cpp
        src/panels/ScriptEditorPanel.cpp
        src/panels/PanelHost.cpp
        src/panels/OutputPanel.cpp
        src/panels/ExplorerPanel.cpp
        src/panels/ExplorerPanelInstance.cpp
        src/panels/PropertiesPanel.cpp)
    target_compile_features(RobloxStudio PRIVATE cxx_std_17)
    # Test-mode flags (--selftest etc.) exist only in Debug builds.
    target_compile_definitions(RobloxStudio PRIVATE $<$<CONFIG:Debug>:ROBLOX_TEST_MODES=1>)
    target_include_directories(RobloxStudio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/../RobloxPlatform/src)
    target_link_libraries(RobloxStudio PRIVATE
        RobloxPlatform::Runtime RobloxPlatform::PlatformOS RobloxPlatform::Assets RobloxPlatform::RendererGL
        RobloxPlatform::UI RobloxPlatform::UIQt)
    if(EXISTS "$ENV{VULKAN_SDK}/Include/vulkan/vulkan.h")
        target_include_directories(RobloxStudio PRIVATE "$ENV{VULKAN_SDK}/Include")
    endif()
    roblox_apply_warnings(RobloxStudio)

    # Qt4.8.5 (vendored old-tree, PE x86, VS2019 v142 ABI) - Jude CLAIM #43.
    set(ROBLOX_QT4_ROOT "C:/Users/root/Documents/-- Projects --/Hm/ROBLOX2016/Library/Qt" CACHE PATH "Vendored old-tree Qt 4.8.5 (Win32, VS2019 v142)")
    if(EXISTS "${ROBLOX_QT4_ROOT}/include")
        target_include_directories(RobloxStudio PRIVATE
            "${ROBLOX_QT4_ROOT}/include/QtCore" "${ROBLOX_QT4_ROOT}/include/QtGui" "${ROBLOX_QT4_ROOT}/include")
        target_compile_definitions(RobloxStudio PRIVATE
            WIN32 QT_THREAD_SUPPORT QT_NO_KEYWORDS QT_DLL QT_GUI_LIB QT_CORE_LIB
            $<$<CONFIG:Debug>:_DEBUG>)
        target_link_libraries(RobloxStudio PRIVATE
            "$<IF:$<CONFIG:Debug>,${ROBLOX_QT4_ROOT}/lib/QtGuid4.lib,${ROBLOX_QT4_ROOT}/lib/QtGui4.lib>"
            "$<IF:$<CONFIG:Debug>,${ROBLOX_QT4_ROOT}/lib/QtCored4.lib,${ROBLOX_QT4_ROOT}/lib/QtCore4.lib>"
            user32 gdi32 advapi32 shell32 ole32 oleaut32 imm32 winmm ws2_32)
        # Qt4 moc (AUTOMOC cannot find it - no CMake package for Qt4).
        add_custom_command(
            OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/moc_StudioViewport.cpp
            COMMAND "${ROBLOX_QT4_ROOT}/bin/moc.exe"
                -I${CMAKE_CURRENT_SOURCE_DIR}/src
                -I${ROBLOX_QT4_ROOT}/include/QtCore
                -I${ROBLOX_QT4_ROOT}/include/QtGui
                -I${ROBLOX_QT4_ROOT}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/src/viewport/StudioViewport.h
                -o ${CMAKE_CURRENT_BINARY_DIR}/moc_StudioViewport.cpp
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/viewport/StudioViewport.h
            COMMENT "moc StudioViewport (Qt4)")
        target_sources(RobloxStudio PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/moc_StudioViewport.cpp)
        add_custom_command(
            OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/moc_PropertiesPanel.cpp
            COMMAND "${ROBLOX_QT4_ROOT}/bin/moc.exe"
                -I${CMAKE_CURRENT_SOURCE_DIR}/src
                -I${ROBLOX_QT4_ROOT}/include/QtCore
                -I${ROBLOX_QT4_ROOT}/include/QtGui
                -I${ROBLOX_QT4_ROOT}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/src/panels/PropertiesPanel.h
                -o ${CMAKE_CURRENT_BINARY_DIR}/moc_PropertiesPanel.cpp
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/panels/PropertiesPanel.h
            COMMENT "moc PropertiesPanel (Qt4)")
        target_sources(RobloxStudio PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/moc_PropertiesPanel.cpp)
        add_custom_command(
            OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/moc_StudioCommandBar.cpp
            COMMAND "${ROBLOX_QT4_ROOT}/bin/moc.exe"
                -I${CMAKE_CURRENT_SOURCE_DIR}/src
                -I${ROBLOX_QT4_ROOT}/include/QtCore
                -I${ROBLOX_QT4_ROOT}/include/QtGui
                -I${ROBLOX_QT4_ROOT}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/src/app/StudioCommandBar.h
                -o ${CMAKE_CURRENT_BINARY_DIR}/moc_StudioCommandBar.cpp
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/StudioCommandBar.h
            COMMENT "moc StudioCommandBar (Qt4)")
        target_sources(RobloxStudio PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/moc_StudioCommandBar.cpp)
        add_custom_command(
            OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/moc_StudioRibbon.cpp
            COMMAND "${ROBLOX_QT4_ROOT}/bin/moc.exe"
                -I${CMAKE_CURRENT_SOURCE_DIR}/src
                -I${ROBLOX_QT4_ROOT}/include/QtCore
                -I${ROBLOX_QT4_ROOT}/include/QtGui
                -I${ROBLOX_QT4_ROOT}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/src/app/StudioRibbon.h
                -o ${CMAKE_CURRENT_BINARY_DIR}/moc_StudioRibbon.cpp
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/StudioRibbon.h
            COMMENT "moc StudioRibbon (Qt4)")
        target_sources(RobloxStudio PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/moc_StudioRibbon.cpp)
        add_custom_command(
            OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/moc_PlaySession.cpp
            COMMAND "${ROBLOX_QT4_ROOT}/bin/moc.exe"
                -I${CMAKE_CURRENT_SOURCE_DIR}/src
                -I${ROBLOX_QT4_ROOT}/include/QtCore
                -I${ROBLOX_QT4_ROOT}/include/QtGui
                -I${ROBLOX_QT4_ROOT}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/src/app/PlaySession.h
                -o ${CMAKE_CURRENT_BINARY_DIR}/moc_PlaySession.cpp
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/PlaySession.h
            COMMENT "moc PlaySession (Qt4)")
        target_sources(RobloxStudio PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/moc_PlaySession.cpp)
        # Stage matching Qt DLLs beside the exe.
        add_custom_command(TARGET RobloxStudio POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<IF:$<CONFIG:Debug>,${ROBLOX_QT4_ROOT}/bin/QtGuid4.dll,${ROBLOX_QT4_ROOT}/bin/QtGui4.dll>"
                "$<IF:$<CONFIG:Debug>,${ROBLOX_QT4_ROOT}/bin/QtCored4.dll,${ROBLOX_QT4_ROOT}/bin/QtCore4.dll>"
                "$<TARGET_FILE_DIR:RobloxStudio>/"
            COMMENT "Stage Qt4 DLLs")
    else()
        message(WARNING "ROBLOX_QT4_ROOT not found (${ROBLOX_QT4_ROOT}); Studio Win32 build will fail on Qt headers.")
    endif()

    # Vulkan x86 only when a linkable Lib32 loader exists (absent in SDK 1.4.341.1).
    set(_roblox_studio_vulkan_x86 FALSE)
    if(EXISTS "$ENV{VULKAN_SDK}/Lib32/vulkan-1.lib")
        set(_roblox_studio_vulkan_x86 TRUE)
    endif()
    target_compile_definitions(RobloxStudio PRIVATE ROBLOX_STUDIO_VULKAN=$<BOOL:${_roblox_studio_vulkan_x86}>)
    if(_roblox_studio_vulkan_x86)
        target_link_libraries(RobloxStudio PRIVATE RobloxPlatform::RendererVulkan)
    endif()
endif()

if(ROBLOX_BUILD_SHADER_COMPILER AND NOT TARGET ShaderCompiler)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../tools ${CMAKE_CURRENT_BINARY_DIR}/tools)
endif()
