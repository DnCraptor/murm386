# Build for the host, independently of the Pico cross toolchain.
set(ELF2EZ_HOST_TOOL "" CACHE FILEPATH "Optional prebuilt host elf2ez with FRANK support")
if(ELF2EZ_HOST_TOOL)
    if(NOT EXISTS "${ELF2EZ_HOST_TOOL}")
        message(FATAL_ERROR "Missing ELF2EZ_HOST_TOOL: ${ELF2EZ_HOST_TOOL}")
    endif()
    set(converter "${ELF2EZ_HOST_TOOL}")
    return()
endif()

include(ExternalProject)
set(host_dir "${CMAKE_CURRENT_BINARY_DIR}/host-elf2ez")
set(converter "${host_dir}/elf2ez")
set(host_args)
if(CMAKE_HOST_WIN32)
    string(APPEND converter ".exe")
    find_program(ELF2EZ_HOST_GCC NAMES gcc.exe NO_CMAKE_FIND_ROOT_PATH REQUIRED)
    list(APPEND host_args "-DCMAKE_C_COMPILER:FILEPATH=${ELF2EZ_HOST_GCC}")
    if(CMAKE_GENERATOR MATCHES "^Ninja")
        list(APPEND host_args -G Ninja "-DCMAKE_MAKE_PROGRAM:FILEPATH=${CMAKE_MAKE_PROGRAM}")
    else()
        list(APPEND host_args -G "MinGW Makefiles")
    endif()
endif()
ExternalProject_Add(fc_host_elf2ez
    SOURCE_DIR "${APPS}/elf2ez" BINARY_DIR "${host_dir}"
    CONFIGURE_COMMAND "${CMAKE_COMMAND}" -S <SOURCE_DIR> -B <BINARY_DIR>
        ${host_args} -DCMAKE_TOOLCHAIN_FILE:FILEPATH= -DCMAKE_BUILD_TYPE=Release
        -DELF2EZ_HOST=ON "-DELF2EZ_HOST_OUTPUT_DIR:PATH=${host_dir}"
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config Release --target elf2ez
    BUILD_ALWAYS TRUE BUILD_BYPRODUCTS "${converter}" INSTALL_COMMAND "")
set(converter_dependency fc_host_elf2ez)
