cmake_minimum_required(VERSION 3.22)

# Native TACTICAL.EXE for UFO: Enemy Unknown (replaces UFO2EXE\TACTICAL.EXE).
# The platform, resources, sound and music are the native GEOSCAPE's.
set(PICO_BOARD pico2 CACHE STRING "Pico SDK board")
set(PICO_NO_PICOTOOL ON)
include(../../pico_sdk_import.cmake)
project(tactical C ASM)
pico_sdk_init()

if(NOT PICO_PLATFORM STREQUAL "rp2350-arm-s")
    message(FATAL_ERROR "TACTICAL requires the RP2350 Arm platform")
endif()

if(NOT DEFINED ELF2EZ_TOOL)
    set(ELF2EZ_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/elf2ez${CMAKE_HOST_EXECUTABLE_SUFFIX}")
endif()

set(GEOSCAPE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../geoscape)

add_executable(tactical
    tc_main.c
    tc_map.c
    tc_draw.c
    tc_org.c
    tc_units.c
    tc_panel.c
    tc_sight.c
    tc_walk.c
    tc_text.c
    tc_turn.c
    tc_inv.c
    tc_fire.c
    tc_blast.c
    tc_kit.c
    tc_ai.c
    tc_end.c
    tc_info.c
    tc_save.c
    tc_sound.c
    ${GEOSCAPE_DIR}/gs_res.c
    ${GEOSCAPE_DIR}/gs_ui.c
    ${GEOSCAPE_DIR}/gs_sound.c
    ${GEOSCAPE_DIR}/gs_music.c
    ${GEOSCAPE_DIR}/gs_plat_ez.c
    ../api/crt0.c
    ../api/crt0.S
)

include(../api/native-dos-runtime.cmake)
native_dos_runtime_attach(tactical)

target_include_directories(tactical PRIVATE ${GEOSCAPE_DIR})
target_compile_features(tactical PRIVATE c_std_11)
target_compile_options(tactical PRIVATE
    -O2 -Wall -Wextra
    -fno-pic -fno-pie -fno-jump-tables -fno-unwind-tables -fno-asynchronous-unwind-tables
)
target_link_options(tactical PRIVATE -r -nostdlib -no-pie)

add_custom_command(TARGET tactical POST_BUILD
    COMMAND "${ELF2EZ_TOOL}" /y --thumb2 -o
        "${CMAKE_CURRENT_BINARY_DIR}/TACTICAL.EXE" "$<TARGET_FILE:tactical>"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/TACTICAL.EXE"
    VERBATIM
)
