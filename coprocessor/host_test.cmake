# Separate HOST transport smoke test; no x86, video, audio, SD or PSRAM drivers.
if(NOT PICO_PLATFORM STREQUAL "rp2350-arm-s")
    message(FATAL_ERROR "EXT HOST test requires RP2350 Arm")
endif()
if(NOT CPU_SPEED STREQUAL "504")
    message(FATAL_ERROR "EXT PIO sweep requires CPU_SPEED=504 for 60/48/32 MBd")
endif()
message(STATUS "EXT RPC: PIO-only 60/48/32 MBd; 4+4 EXT2/4/6/8 and EXT18/22/24/26")
if(NOT DEFINED RPC_HOST_DMA_TX)
    set(RPC_HOST_DMA_TX OFF CACHE BOOL "Experimental HOST request DMA TX")
endif()
if(RPC_HOST_DMA_TX)
    set(_ext_tx_suffix dmatx)
else()
    set(_ext_tx_suffix cputx)
endif()
message(STATUS "EXT RPC HOST TX: ${_ext_tx_suffix}")
set(BUILD_NAME "m1p2-EXT2-HOST-TEST-${CPU_SPEED}MHz-${FIRMWARE_VERSION}-pio604832-r22-${_ext_tx_suffix}")
if(EXT_WIDE_TRAIN_TEST)
    set(EXT_WIDE_WIRED_MASK "0x003f" CACHE STRING "M1-M2 forward training wiring allowlist")
    string(APPEND BUILD_NAME "-train")
    message(STATUS "EXT wide training: 1 MBd; wiring mask ${EXT_WIDE_WIRED_MASK}")
endif()
add_executable(${BUILD_NAME}
    coprocessor/ext_host_test.c
    coprocessor/ext_sio.c
    coprocessor/ext_wire.c
)
target_include_directories(${BUILD_NAME} PRIVATE src coprocessor)
target_compile_definitions(${BUILD_NAME} PRIVATE BOARD_M1=1 RP2350_BUILD=1
    CPU_CLOCK_MHZ=${CPU_SPEED} CPU_VOLTAGE=${CPU_VOLTAGE}
    RPC_HOST_DMA_TX=$<BOOL:${RPC_HOST_DMA_TX}>)
if(EXT_WIDE_TRAIN_TEST)
    target_compile_definitions(${BUILD_NAME} PRIVATE EXT_WIDE_TRAIN_TEST=1
        EXT_WIDE_WIRED_MASK=${EXT_WIDE_WIRED_MASK})
endif()
target_compile_options(${BUILD_NAME} PRIVATE -O3 -ffunction-sections -fdata-sections)
pico_generate_pio_header(${BUILD_NAME} ${CMAKE_CURRENT_LIST_DIR}/ext_uart.pio)
target_link_libraries(${BUILD_NAME} PRIVATE pico_stdlib hardware_gpio hardware_sync hardware_pio hardware_clocks hardware_vreg hardware_dma)
pico_enable_stdio_uart(${BUILD_NAME} 0)
pico_enable_stdio_usb(${BUILD_NAME} 0)
set_property(TARGET ${BUILD_NAME} PROPERTY ARCHIVE_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
pico_add_extra_outputs(${BUILD_NAME})
message(STATUS "EXT HOST test: ${OUTPUT_DIR}/${BUILD_NAME}.uf2 (${CPU_SPEED} MHz)")
