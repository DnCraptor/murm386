cmake_minimum_required(VERSION 3.22)

set(PICO_BOARD pico2 CACHE STRING "Pico SDK board")
set(PICO_NO_PICOTOOL ON)
include(../../pico_sdk_import.cmake)
project(ufoxip C ASM)
pico_sdk_init()

if(NOT PICO_PLATFORM STREQUAL "rp2350-arm-s")
    message(FATAL_ERROR "UFOXIP requires the RP2350 Arm platform")
endif()

if(NOT DEFINED ELF2EZ_TOOL)
    set(ELF2EZ_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/elf2ez${CMAKE_HOST_EXECUTABLE_SUFFIX}")
endif()

add_executable(ufoxip
    ufoxip.c
    ../api/crt0.c
    ../api/crt0.S
)

set(NATIVE_DOS_EZ_XIP ON)
include(../api/native-dos-runtime.cmake)
native_dos_runtime_attach(ufoxip)

target_compile_features(ufoxip PRIVATE c_std_11)
target_compile_options(ufoxip PRIVATE
    -fno-pic -fno-pie -fno-jump-tables -fno-unwind-tables -fno-asynchronous-unwind-tables
)
target_link_options(ufoxip PRIVATE -r -nostdlib -no-pie)

add_custom_command(TARGET ufoxip POST_BUILD
    COMMAND "${ELF2EZ_TOOL}" /y --thumb2 --xip -o
        "${CMAKE_CURRENT_BINARY_DIR}/UFOXIP.EXE" "$<TARGET_FILE:ufoxip>"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/UFOXIP.EXE"
    VERBATIM
)
