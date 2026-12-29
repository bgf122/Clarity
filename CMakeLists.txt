cmake_minimum_required(VERSION 3.20)
project(Clarity VERSION 0.1.43 LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "Anarchy Online is 32-bit: configure with -A Win32")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: no runtime DLL dependency in the client folder.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(DEPLOY_DIR "" CACHE PATH "Client folder the built dinput.dll is copied to (empty = no copy)")

set(MH ${CMAKE_SOURCE_DIR}/third_party/minhook)
add_library(minhook STATIC
    ${MH}/src/buffer.c
    ${MH}/src/hook.c
    ${MH}/src/trampoline.c
    ${MH}/src/hde/hde32.c
)
target_include_directories(minhook PUBLIC ${MH}/include)

# Version header and VERSIONINFO resource (ProductName "Clarity", read by the AoForge installer).
configure_file(src/version.h.in ${CMAKE_BINARY_DIR}/generated/version.h)
configure_file(src/clarity.rc.in ${CMAKE_BINARY_DIR}/generated/clarity.rc)

add_library(clarity SHARED
    src/main.cpp
    src/proxy/dinput_proxy.cpp
    src/proxy/dinput.def
    src/core/chat.cpp
    src/core/config.cpp
    src/core/dungeon.cpp
    src/core/dock.cpp
    src/core/frame_paint.cpp
    src/core/game.cpp
    src/core/gui.cpp
    src/core/hooks.cpp
    src/core/log.cpp
    src/core/n3.cpp
    src/core/planet.cpp
    src/core/text_raster.cpp
    src/core/threat.cpp
    src/core/wndproc.cpp
    src/features/fct/fct.cpp
    src/features/fct/atlas.cpp
    src/features/settings/settings.cpp
    src/features/nameplates/nameplates.cpp
    src/features/hideui/hideui.cpp
    src/features/hotkeys/hotkeys.cpp
    src/features/raidframes/raidframes.cpp
    src/features/raidframes/rf_paint.cpp
    src/features/bars/bars.cpp
    src/features/effects/effects.cpp
    src/features/pfmap/pfmap.cpp
    src/features/minimap/minimap.cpp
    src/features/minimap/mm_rooms.cpp
    src/features/timers/timers.cpp
    src/features/actionbars/ab_paint.cpp
    src/features/actionbars/actionbars.cpp
    src/features/buffs/buff_paint.cpp
    src/features/buffs/buffs.cpp
    src/features/missionmap/mm_list.cpp
    src/features/missionmap/mm_marker.cpp
    src/features/missionmap/mm_view.cpp
    src/features/missionmap/missionmap.cpp
    src/features/mishroll/mishroll.cpp
    src/features/mishroll/mr_paint.cpp
    src/features/auras/au_paint.cpp
    src/features/auras/auras.cpp
    src/features/lootroll/lr_parse.cpp
    src/features/lootroll/lr_paint.cpp
    src/features/lootroll/lootroll.cpp
    src/features/teamloot/tl_paint.cpp
    src/features/teamloot/tl_parse.cpp
    src/features/teamloot/teamloot.cpp
    src/features/menu/cm_paint.cpp
    src/features/menu/menu.cpp
    src/features/meter/dm_data.cpp
    src/features/meter/dm_paint.cpp
    src/features/meter/meter.cpp
    src/features/friends/fr_paint.cpp
    src/features/friends/friends.cpp
    src/features/itemsearch/is_data.cpp
    src/features/itemsearch/is_paint.cpp
    src/features/itemsearch/itemsearch.cpp
    ${CMAKE_BINARY_DIR}/generated/clarity.rc
)
set_target_properties(clarity PROPERTIES OUTPUT_NAME dinput)
target_compile_definitions(clarity PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(clarity PRIVATE /W4 /permissive- /utf-8)
target_include_directories(clarity PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(clarity PRIVATE minhook user32 ole32 windowscodecs)

if(DEPLOY_DIR)
    add_custom_command(TARGET clarity POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:clarity> "${DEPLOY_DIR}/dinput.dll"
        COMMENT "Deploying dinput.dll to ${DEPLOY_DIR}")
endif()

# Draws Clarity's painted parts (the action bars, the buff frame) to PNGs without the game, to look at before
# testing in game:  clarity_preview.exe <out dir> [folder of the game's icon PNGs]
add_executable(clarity_preview
    tools/preview/preview.cpp
    src/core/text_raster.cpp
    src/core/frame_paint.cpp
    src/features/actionbars/ab_paint.cpp
    src/features/buffs/buff_paint.cpp
    src/features/missionmap/mm_list.cpp
    src/features/missionmap/mm_marker.cpp
    src/features/mishroll/mr_paint.cpp
    src/features/auras/au_paint.cpp
    src/features/lootroll/lr_paint.cpp
    src/features/menu/cm_paint.cpp
    src/features/teamloot/tl_paint.cpp
    src/features/minimap/mm_rooms.cpp
    src/features/raidframes/rf_paint.cpp
    src/features/meter/dm_data.cpp
    src/features/meter/dm_paint.cpp
    src/features/friends/fr_paint.cpp
    src/features/itemsearch/is_data.cpp
    src/features/itemsearch/is_paint.cpp
)
target_compile_definitions(clarity_preview PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
target_compile_options(clarity_preview PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(clarity_preview PRIVATE user32 gdi32 ole32 windowscodecs)
