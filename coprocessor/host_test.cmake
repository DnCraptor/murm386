# Separate HOST transport smoke test; no x86, video, audio, SD or PSRAM drivers.
if(NOT PICO_PLATFORM STREQUAL "rp2350-arm-s")
    message(FATAL_ERROR "EXT HOST test requires RP2350 Arm")
endif()
if(NOT CPU_SPEED MATCHES "^(150|252|378|504)$")
    message(FATAL_ERROR "EXT HOST test requires CPU_SPEED=150, 252, 378 or 504")
endif()
include(${CMAKE_CURRENT_LIST_DIR}/rpc_rate.cmake)
set(BUILD_NAME "m1p2-EXT2-HOST-TEST-${CPU_SPEED}MHz-${FIRMWARE_VERSION}")
if(NOT RPC_FIXED_BOD STREQUAL "")
    string(APPEND BUILD_NAME "-rpc${RPC_FIXED_BOD}")
endif()
add_executable(${BUILD_NAME}
    coprocessor/ext_host_test.c
    coprocessor/ext_sio.c
    coprocessor/ext_wire.c
)
target_include_directories(${BUILD_NAME} PRIVATE src coprocessor)
target_compile_definitions(${BUILD_NAME} PRIVATE BOARD_M1=1 RP2350_BUILD=1
    CPU_CLOCK_MHZ=${CPU_SPEED} CPU_VOLTAGE=${CPU_VOLTAGE})
ext_rpc_rate_definition(${BUILD_NAME})
target_compile_options(${BUILD_NAME} PRIVATE -O3 -ffunction-sections -fdata-sections)
pico_generate_pio_header(${BUILD_NAME} ${CMAKE_CURRENT_LIST_DIR}/ext_uart.pio)
target_link_libraries(${BUILD_NAME} PRIVATE pico_stdlib hardware_gpio hardware_sync hardware_pio hardware_clocks hardware_vreg)
pico_enable_stdio_uart(${BUILD_NAME} 0)
pico_enable_stdio_usb(${BUILD_NAME} 0)
set_property(TARGET ${BUILD_NAME} PROPERTY ARCHIVE_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
pico_add_extra_outputs(${BUILD_NAME})
message(STATUS "EXT HOST test: ${OUTPUT_DIR}/${BUILD_NAME}.uf2 (${CPU_SPEED} MHz)")
