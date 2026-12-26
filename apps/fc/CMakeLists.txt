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
find_package(Python3 REQUIRED COMPONENTS Interpreter)
get_filename_component(APPS ".." ABSOLUTE)
set(API "${APPS}/api")
include("${API}/ez-publish.cmake")
include(host-elf2ez.cmake)

# Only the Lua and media sources come from frank-dev. Never add its
# top-level firmware project to the Pico SDK build.
set(FC_FRANK_DEV_DIR "" CACHE PATH "Local frank-dev v1.00 sources for offline builds")
if(FC_FRANK_DEV_DIR)
    set(FRANK "${FC_FRANK_DEV_DIR}")
else()
    include(FetchContent)
    FetchContent_Declare(fc_frank
        GIT_REPOSITORY https://github.com/rh1tech/frank-dev.git
        GIT_TAG ab53dbd596049701e0a99f84ee65feaacbfca550
        GIT_SUBMODULES ""
        SOURCE_SUBDIR third_party/lua)
    FetchContent_MakeAvailable(fc_frank)
    set(FRANK "${fc_frank_SOURCE_DIR}")
endif()
set(THIRD "${FRANK}/third_party")
if(NOT EXISTS "${FRANK}/src/lua/lua_run.c" OR NOT EXISTS "${THIRD}/media/dr_wav.h")
    message(FATAL_ERROR "FC_FRANK_DEV_DIR must point to the frank-dev v1.00 source tree")
endif()

# Only EZ files are published. Converting in the build tree also leaves
# the last working copy intact if a compiler or elf2ez fails.
function(fc_publish name)
    set(input "${name}_elf")
    pico_enable_stdio_uart(${input} 0)
    pico_enable_stdio_usb(${input} 0)
    target_link_options(${input} PRIVATE -nostdlib -r)
    set(image "${CMAKE_CURRENT_BINARY_DIR}/${name}.com")
    add_custom_command(OUTPUT "${image}"
        COMMAND "${converter}" /y ${ARGN} -o "${name}.com" "$<TARGET_FILE_NAME:${input}>"
        DEPENDS ${input} ${converter_dependency} "${converter}"
        VERBATIM)
    add_custom_target(${name}
        COMMAND "${CMAKE_COMMAND}" "-DIMAGE=${image}" "-DDEST=${COMPILED_FDOS}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/publish.cmake"
        DEPENDS "${image}" VERBATIM)
endfunction()

add_executable(fdc_elf cmdr.c ui.c text.c view.c fs.c screen.c
    doc.c ide.c hl.c filedlg.c lang.c run.c ../api/dos_spawn.c
    ../api/crt0.c ../api/crt0.S)
include("${API}/native-dos-runtime.cmake")
native_dos_runtime_attach(fdc_elf)
target_compile_options(fdc_elf PRIVATE -Os -fno-builtin -fno-jump-tables
    -ffunction-sections -fdata-sections -mfloat-abi=soft)
target_link_options(fdc_elf PRIVATE -mfloat-abi=soft)
fc_publish(fdc)

# FRANK applications use named imports. elf2ez creates their entry
# trampolines and their stack requirements, without the DOS CRT.
function(fc_frank_app name)
    add_executable(${name}_elf ${ARGN})
    target_include_directories(${name}_elf PRIVATE "${FRANK}/src/cc/include")
    target_compile_options(${name}_elf PRIVATE -mcpu=cortex-m33 -mthumb
        -mfloat-abi=softfp -mfpu=fpv5-sp-d16 -Os -ffreestanding -fno-builtin
        -fno-common -fno-short-enums -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-pic)
    fc_publish(${name} --thumb2)
endfunction()

set(gen "${CMAKE_CURRENT_BINARY_DIR}/lua")
add_custom_command(OUTPUT "${gen}/driver.c" "${gen}/bindings.c"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/helpers/prepare_lua.py" "${FRANK}" "${gen}"
    DEPENDS helpers/prepare_lua.py "${FRANK}/src/lua/lua_run.c" "${FRANK}/src/lua/lfk.c"
    VERBATIM)
file(GLOB lua_sources CONFIGURE_DEPENDS "${THIRD}/lua/*.c")
fc_frank_app(fdlua ${lua_sources} "${gen}/driver.c" "${gen}/bindings.c"
    "${FRANK}/src/util/text.c" "${THIRD}/cjson/cJSON.c" helpers/lua_main.c)
target_include_directories(fdlua_elf PRIVATE "${THIRD}/lua" "${FRANK}/src" helpers)
target_compile_options(fdlua_elf PRIVATE -include "${CMAKE_CURRENT_SOURCE_DIR}/helpers/config.h")

fc_frank_app(fdmedia helpers/media.c "${THIRD}/media/hxcmod.c")
target_include_directories(fdmedia_elf PRIVATE "${THIRD}/media")

add_custom_target(fdhelpers DEPENDS fdlua fdmedia)
add_custom_target(fc ALL DEPENDS fdc fdhelpers)
