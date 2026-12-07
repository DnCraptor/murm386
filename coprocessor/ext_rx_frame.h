#pragma once
#include <stdint.h>
#include "ext_rpc.h"

/* SYNC (2), complete RPC frame (header + payload), CRC16 (2).
 * A finite DMA transfer cannot lap the consumer. Each new request is
 * armed before the first byte of the preceding response is sent. */
enum { EXT_RX_FRAME_WORDS = EXT_RPC_FRAME + 4u };
static inline unsigned ext_rx_produced(uint32_t remaining) {
    return EXT_RX_FRAME_WORDS - remaining;
}
static inline int ext_rx_cursor_valid(uint32_t remaining, unsigned consumed) {
    return remaining <= EXT_RX_FRAME_WORDS && consumed <= ext_rx_produced(remaining);
}
