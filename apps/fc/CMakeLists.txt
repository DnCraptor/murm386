# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.22)
set(PICO_BOARD pico CACHE STRING "Board type")
include("${CMAKE_CURRENT_SOURCE_DIR}/../elf2ez/pico_sdk_import.cmake")
project(fc C CXX ASM)
pico_sdk_init()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_executable(fc cmdr.c ui.c text.c view.c fs.c screen.c)
include("${CMAKE_CURRENT_SOURCE_DIR}/../api/native-dos-runtime.cmake")
native_dos_runtime_attach(fc)
target_compile_definitions(fc PRIVATE ELF_MODE)
target_compile_options(fc PRIVATE -fno-builtin -fno-jump-tables -Os)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/../elf2ez/memmap.ld.in" memmap.ld @ONLY)
pico_set_linker_script(fc "${CMAKE_CURRENT_BINARY_DIR}/memmap.ld")
pico_enable_stdio_uart(fc 0)
pico_enable_stdio_usb(fc 0)
target_link_options(fc PRIVATE -r)
add_custom_command(TARGET fc POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DINPUT=$<TARGET_FILE:fc>
        -P "${CMAKE_CURRENT_SOURCE_DIR}/../elf2ez/check_unresolved.cmake"
    COMMAND ${CMAKE_OBJCOPY} --strip-debug $<TARGET_FILE:fc>
        "${CMAKE_CURRENT_SOURCE_DIR}/../compiled/fdc.com"
    VERBATIM)
