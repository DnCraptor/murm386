# Stable diagnostic ID: source contents plus relevant build settings.
# CMake reconfigures when any hashed input changes.
file(GLOB _ext_id_files CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/*.c" "${CMAKE_CURRENT_LIST_DIR}/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/*.pio" "${CMAKE_CURRENT_LIST_DIR}/*.cmake")
list(SORT _ext_id_files)
set(_ext_id_input "${BUILD_NAME}|${CPU_SPEED}|${CPU_VOLTAGE}|${PSRAM_SPEED}|${SLAVE_PSRAM}|${FORCE_VGA}|${FORCE_HDMI}|${RPC_FIXED_BOD}|${RPC_EXT6_TEST_BOD}|${RPC_TEST_REVERSE}|${CMAKE_BUILD_TYPE}|${CMAKE_C_COMPILER_VERSION}")
foreach(_file IN LISTS _ext_id_files)
    file(SHA256 "${_file}" _hash)
    string(APPEND _ext_id_input "|${_hash}")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_ext_id_files})
string(SHA256 _ext_id_hash "${_ext_id_input}")
string(SUBSTRING "${_ext_id_hash}" 0 8 EXT_BUILD_ID_HEX)
string(TOUPPER "${EXT_BUILD_ID_HEX}" EXT_BUILD_ID_HEX)
string(APPEND BUILD_NAME "-id${EXT_BUILD_ID_HEX}")
message(STATUS "EXT build ID: ${EXT_BUILD_ID_HEX}")
