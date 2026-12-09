# Autonomous EXT SVGA firmware; intentionally independent of the C2 slave.
if(NOT PICO_PLATFORM STREQUAL "rp2350-arm-s" OR NOT CPU_SPEED STREQUAL "504")
    message(FATAL_ERROR "The initial EXT SVGA slave requires RP2350 Arm at 504 MHz")
endif()
if(NOT COMMAND pico_add_linker_script_override_path)
    message(FATAL_ERROR "EXT SVGA slave requires the Pico SDK 2.3.1 linker includes")
endif()
option(SLAVE_PSRAM "Probe optional QMI PSRAM for the last 11 KiB of guest VRAM" ON)

# Match the standalone firmware naming convention, including version.txt.
string(APPEND BUILD_NAME "-1.6V-P${PSRAM_SPEED}-${FIRMWARE_VERSION}")
if(NOT SLAVE_PSRAM)
    string(APPEND BUILD_NAME "-nopsram")
endif()
if(EXT_LINK_TEST)
    string(APPEND BUILD_NAME "-ext2-pio604832-r22")
    message(STATUS "EXT RPC: passive PIO listeners at 60/48/32 MBd; DMA RX during RPC")
    if(EXT_WIDE_TRAIN_TEST)
        string(APPEND BUILD_NAME "-train")
        message(STATUS "EXT wide training: full GPIO input snapshot at 1 MBd")
    endif()
endif()

add_executable(${BUILD_NAME}
    coprocessor/svga_main.c
    coprocessor/svga_vram.c
    coprocessor/svga_scanout.c
    coprocessor/ext_rpc.c
    coprocessor/svga_rpc.c
    src/vga.c
    drivers/hdmi-hstx/hstx_video.c
)
if(EXT_LINK_TEST)
    target_sources(${BUILD_NAME} PRIVATE coprocessor/ext_sio.c coprocessor/ext_wire.c)
    target_compile_definitions(${BUILD_NAME} PRIVATE EXT_LINK_TEST=1)
    if(EXT_WIDE_TRAIN_TEST)
        target_compile_definitions(${BUILD_NAME} PRIVATE EXT_WIDE_TRAIN_TEST=1)
    endif()
    pico_generate_pio_header(${BUILD_NAME} ${CMAKE_CURRENT_LIST_DIR}/ext_uart.pio)
    target_link_libraries(${BUILD_NAME} PRIVATE hardware_pio)
endif()
# Keep the resident dispatcher and overlay renderer code compact.
set_source_files_properties(coprocessor/svga_scanout.c PROPERTIES COMPILE_OPTIONS "-Os;-fno-ipa-cp-clone")
if(SLAVE_PSRAM)
    target_sources(${BUILD_NAME} PRIVATE drivers/psram/psram_init.c)
endif()
target_include_directories(${BUILD_NAME} PRIVATE
    src drivers/hdmi-hstx drivers/psram coprocessor
)
target_compile_definitions(${BUILD_NAME} PRIVATE
    BOARD_M2=1 RP2350_BUILD=1 MURM_EXT_SLAVE=1 HSTX_COMPACT_SCANOUT=1
    CPU_CLOCK_MHZ=${CPU_SPEED} CPU_VOLTAGE=${CPU_VOLTAGE}
    PSRAM_MAX_FREQ_MHZ=${PSRAM_SPEED}
    SLAVE_PSRAM=$<BOOL:${SLAVE_PSRAM}>
    FORCE_VGA=$<BOOL:${FORCE_VGA}> FORCE_HDMI=$<BOOL:${FORCE_HDMI}>
    PICO_STACK_SIZE=0x800 PICO_CORE1_STACK_SIZE=0x400
    # No dynamic allocations or SDK default timer pool in the video slave.
    PICO_HEAP_SIZE=0
    PICO_TIME_DEFAULT_ALARM_POOL_DISABLED=1
    PICO_MALLOC_PANIC=1
)
target_compile_options(${BUILD_NAME} PRIVATE
    -O3 -ffunction-sections -fdata-sections -fno-unwind-tables
    -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns
)
target_link_libraries(${BUILD_NAME} PRIVATE
    pico_stdlib pico_multicore hardware_dma hardware_clocks hardware_vreg hardware_irq
    hardware_resets hardware_gpio hardware_sync hardware_xip_cache hardware_watchdog
)
# SDK startup, vector table, and scratch/stack setup stay unchanged.
# RAM holds only the last 11 KiB of main SRAM; the VRAM is a separate region.
pico_set_linker_script_var(${BUILD_NAME} RAM_ORIGIN 0x2007d400)
pico_set_linker_script_var(${BUILD_NAME} RAM_LENGTH 0x2c00)
pico_add_linker_script_override_path(${BUILD_NAME}
    ${CMAKE_CURRENT_LIST_DIR}/ld GLOB_FILES)
pico_enable_stdio_uart(${BUILD_NAME} 0)
pico_enable_stdio_usb(${BUILD_NAME} 0)
target_link_options(${BUILD_NAME} PRIVATE -Wl,--print-memory-usage,--gc-sections)
# SDK 2.3.1 uses ARCHIVE_OUTPUT_DIRECTORY for the UF2 destination.
set_property(TARGET ${BUILD_NAME} PROPERTY ARCHIVE_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
pico_add_extra_outputs(${BUILD_NAME})
message(STATUS "  Build Name:     ${BUILD_NAME}")
message(STATUS "  UF2 Output:     ${OUTPUT_DIR}/${BUILD_NAME}.uf2")
message(STATUS "EXT SVGA SLAVE: 501 KiB SRAM VRAM + 11 KiB optional PSRAM; HSTX DVI/VGA")
