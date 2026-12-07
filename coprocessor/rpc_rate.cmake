# Empty means adaptive negotiation. Both peers must use the same fixed baud.
# Preserve a normal variable set by the root CMakeLists.txt (CMP0126 OLD).
if(NOT DEFINED RPC_FIXED_BOD)
    set(RPC_FIXED_BOD "" CACHE STRING "Fixed EXT baud in both directions (empty: adaptive)")
endif()
if(NOT RPC_FIXED_BOD STREQUAL "")
    if(NOT RPC_FIXED_BOD MATCHES "^[1-9][0-9]*$" OR RPC_FIXED_BOD GREATER 63000000
       OR RPC_FIXED_BOD LESS 9615)
        message(FATAL_ERROR "RPC_FIXED_BOD must be an integer from 9615 to 63000000, or empty")
    endif()
    math(EXPR _rpc_max_bod "${CPU_SPEED} * 1000000 / 8")
    if(RPC_FIXED_BOD GREATER _rpc_max_bod)
        message(FATAL_ERROR "RPC_FIXED_BOD exceeds the eight-cycle PIO limit (${_rpc_max_bod}) at CPU_SPEED=${CPU_SPEED}")
    endif()
    message(STATUS "EXT RPC: fixed ${RPC_FIXED_BOD} baud; no rate negotiation")
else()
    message(STATUS "EXT RPC: adaptive rate negotiation")
endif()

function(ext_rpc_rate_definition target)
    if(NOT RPC_FIXED_BOD STREQUAL "")
        target_compile_definitions(${target} PRIVATE RPC_FIXED_BOD=${RPC_FIXED_BOD})
    endif()
endfunction()
