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
# Reuse the same Pico SDK import and relocatable link setup as fkas/elf2ez.
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if(EXISTS ${picoVscode})
    include(${picoVscode})
endif()
set(PICO_BOARD pico CACHE STRING "Board type")
include("${CMAKE_CURRENT_SOURCE_DIR}/../elf2ez/pico_sdk_import.cmake")
project(gcc_driver C CXX ASM)
pico_sdk_init()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(GCC_FRANK_DEV_DIR "" CACHE PATH "Optional local checkout of pinned frank-dev v1.00")
# Publish the SDK alongside the existing native tools. Use a normal variable
# so a cached build/GCC path from an older configure cannot redirect staging.
set(GCC_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../compiled")
add_executable(gcc_driver main.c ../api/dos_spawn.c)
include("${CMAKE_CURRENT_SOURCE_DIR}/../api/native-dos-runtime.cmake")
native_dos_runtime_attach(gcc_driver)
target_compile_definitions(gcc_driver PRIVATE ELF_MODE)
target_compile_options(gcc_driver PRIVATE -fno-builtin -fno-jump-tables)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/../elf2ez/memmap.ld.in" memmap.ld @ONLY)
pico_set_linker_script(gcc_driver "${CMAKE_CURRENT_BINARY_DIR}/memmap.ld")
pico_enable_stdio_uart(gcc_driver 0)
pico_enable_stdio_usb(gcc_driver 0)
target_link_options(gcc_driver PRIVATE -r)
add_custom_command(TARGET gcc_driver POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DINPUT=$<TARGET_FILE:gcc_driver>
        -P "${CMAKE_CURRENT_SOURCE_DIR}/../elf2ez/check_unresolved.cmake"
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:gcc_driver>
        "${CMAKE_CURRENT_SOURCE_DIR}/../compiled/gcc.com"
    VERBATIM)
add_custom_target(gcc_sdk ALL
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/stage_headers.py"
        --output "${GCC_SDK_DIR}" "--local=${GCC_FRANK_DEV_DIR}"
    # TCC, FKAS and CC1 already reside in compiled; do not create duplicate
    # uppercase filenames or copy tools onto themselves on Windows.
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_FILE:gcc_driver> "${GCC_SDK_DIR}/gcc.com"
    DEPENDS gcc_driver VERBATIM)
