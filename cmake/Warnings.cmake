# Warnings.cmake - shared warning levels, applied per-target (never global flags).
# folder-architecture.md 2.1 names this file RobloxWarnings.cmake; the Wave-0
# tasking names it Warnings.cmake. This is the single shared warning policy.
include_guard(GLOBAL)

function(roblox_apply_warnings target)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "roblox_apply_warnings: target '${target}' does not exist")
    endif()
    get_target_property(_roblox_type ${target} TYPE)
    if("${_roblox_type}" STREQUAL "INTERFACE_LIBRARY")
        # INTERFACE targets carry no compile options of their own.
        return()
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endfunction()
