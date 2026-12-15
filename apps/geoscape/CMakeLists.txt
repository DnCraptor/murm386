cmake_minimum_required(VERSION 3.22)

# Native GEOSCAPE.EXE for UFO: Enemy Unknown (replaces UFOEXE\GEOSCAPE.EXE).
set(PICO_BOARD pico2 CACHE STRING "Pico SDK board")
set(PICO_NO_PICOTOOL ON)
include(../../pico_sdk_import.cmake)
project(geoscape C ASM)
pico_sdk_init()

if(NOT PICO_PLATFORM STREQUAL "rp2350-arm-s")
    message(FATAL_ERROR "GEOSCAPE requires the RP2350 Arm platform")
endif()

if(NOT DEFINED ELF2EZ_TOOL)
    set(ELF2EZ_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/elf2ez${CMAKE_HOST_EXECUTABLE_SUFFIX}")
endif()

add_executable(geoscape
    gs_main.c
    gs_menu.c
    gs_month.c
    gs_ui.c
    gs_res.c
    gs_save.c
    gs_globe.c
    gs_music.c
    gs_sound.c
    gs_new.c
    gs_craft.c
    gs_ufo.c
    gs_dogfight.c
    gs_econ.c
    gs_base.c
    gs_work.c
    gs_crew.c
    gs_ufoped.c
    gs_graphs.c
    gs_end.c
    gs_basedef.c
    gs_battle.c
    gs_day.c
    gs_debrief.c
    gs_plat_ez.c
    ../api/crt0.c
    ../api/crt0.S
)

include(../api/native-dos-runtime.cmake)
native_dos_runtime_attach(geoscape)

target_compile_features(geoscape PRIVATE c_std_11)
target_compile_options(geoscape PRIVATE
    -O2 -Wall -Wextra
    -fno-pic -fno-pie -fno-jump-tables -fno-unwind-tables -fno-asynchronous-unwind-tables
)
target_link_options(geoscape PRIVATE -r -nostdlib -no-pie)

add_custom_command(TARGET geoscape POST_BUILD
    COMMAND "${ELF2EZ_TOOL}" /y --thumb2 -o
        "${CMAKE_CURRENT_BINARY_DIR}/GEOSCAPE.EXE" "$<TARGET_FILE:geoscape>"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/GEOSCAPE.EXE"
    VERBATIM
)
