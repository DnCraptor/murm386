# Where the native programs go: apps/compiled, laid out as on the board's
# disk (apps/compiled/README.md). The one place that knows the directories;
# every application's CMakeLists.txt includes it:
#
#   include(${CMAKE_CURRENT_SOURCE_DIR}/../api/ez-publish.cmake)
#   ez_publish(doom "${COMPILED_GAMES}/doom/doom.exe")
#
# ez_publish converts the target's relocatable ELF with elf2ez in the build
# directory and only then copies the result, so that a failed build leaves
# the last good file. Further arguments are elf2ez's (--thumb2, --xip).
# ELF2EZ_TOOL names another converter.
include_guard(GLOBAL)

get_filename_component(EZ_REPOSITORY "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(COMPILED_DIR        "${EZ_REPOSITORY}/apps/compiled")
set(COMPILED_WIN        "${COMPILED_DIR}/win31x")           # C:\WINDOWS
set(COMPILED_WIN_SYSTEM "${COMPILED_WIN}/SYSTEM")
set(COMPILED_FDOS       "${COMPILED_DIR}/fdos")             # DOS programs
set(COMPILED_GCC        "${COMPILED_FDOS}/gcc")             # C:\GCC
set(COMPILED_GAMES      "${COMPILED_DIR}/games")

if(NOT DEFINED ELF2EZ_TOOL)
    if(CMAKE_HOST_WIN32)
        set(ELF2EZ_TOOL "${EZ_REPOSITORY}/tools/elf2ez.exe")
    else()
        set(ELF2EZ_TOOL "${EZ_REPOSITORY}/tools/elf2ez")
    endif()
endif()

function(ez_publish target file)
    get_filename_component(directory "${file}" DIRECTORY)
    # (a converter without -o derives a .exe from its input's name)
    set(stage "${CMAKE_CURRENT_BINARY_DIR}/${target}-ez")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${target}> ${stage}.crt
        COMMAND ${ELF2EZ_TOOL} /y ${ARGN} ${stage}.crt
        COMMAND ${CMAKE_COMMAND} -E make_directory ${directory}
        COMMAND ${CMAKE_COMMAND} -E copy ${stage}.exe ${file}
        COMMAND ${CMAKE_COMMAND} -E rm -f ${stage}.crt ${stage}.exe
        VERBATIM
    )
    # what this project publishes, for the build scripts' lists
    set_property(GLOBAL APPEND PROPERTY EZ_PUBLISHED "${file}")
    get_property(files GLOBAL PROPERTY EZ_PUBLISHED)
    set(list "")
    foreach(f IN LISTS files)
        file(RELATIVE_PATH f "${COMPILED_DIR}" "${f}")
        string(APPEND list "${f}\n")
    endforeach()
    file(WRITE "${CMAKE_BINARY_DIR}/published.txt" "${list}")
endfunction()
