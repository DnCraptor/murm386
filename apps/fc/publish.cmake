# Catch a stale or incompatible host converter before replacing a DOS command.
file(READ "${IMAGE}" signature LIMIT 2 HEX)
if(NOT signature STREQUAL "455a")
    message(FATAL_ERROR "Expected an EZ image from elf2ez: ${IMAGE}")
endif()
file(MAKE_DIRECTORY "${DEST}")
get_filename_component(filename "${IMAGE}" NAME)
file(COPY_FILE "${IMAGE}" "${DEST}/${filename}" ONLY_IF_DIFFERENT)
