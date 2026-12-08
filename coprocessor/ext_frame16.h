#pragma once
#include <stdbool.h>
#include "ext_lane_codec.h"
#include "ext_return_codec.h"

/* Only a full mask changes framing. All four 8-bit RX samples fit a
 * single FIFO word; the existing 2-lane timing also handles four symbols. */
enum { EXT_FRAME16_VALID = 0x100u };
static inline unsigned ext_frame_symbols(unsigned lanes) {
    return lanes==15 ? 4u : ext_symbols(lanes);
}
/* Each byte contains one four-lane sample. Normalize all four samples
 * in parallel, then collapse adjacent nibbles and the two halfwords.
 * Mask the unused pin bits before folding; the wire remains inverted. */
static inline uint16_t ext_frame16_collapse(uint32_t nibbles) {
    uint32_t x=(nibbles | (nibbles>>4)) & 0x00ff00ffu;
    return (uint16_t)~(x | (x>>8));
}
static inline uint16_t ext_frame16_forward(uint32_t word) {
    return ext_frame16_collapse((word & 0x03030303u) |
                               ((word>>4) & 0x0c0c0c0cu));
}
static inline uint16_t ext_frame16_return(uint32_t word) {
    return ext_frame16_collapse((word & 0x01010101u) |
                               ((word>>3) & 0x0e0e0e0eu));
}
static inline bool ext_frame16_queue(uint16_t *pending,uint8_t value,uint16_t *pair) {
    if (!*pending) {
        *pending=EXT_FRAME16_VALID | value;
        return false;
    }
    *pair=(uint8_t)*pending | ((uint16_t)value<<8);
    *pending=0;
    return true;
}
static inline uint8_t ext_frame16_split(uint16_t *pending,uint16_t pair) {
    *pending=EXT_FRAME16_VALID | (pair>>8);
    return (uint8_t)pair;
}
static inline bool ext_frame16_take(uint16_t *pending,uint8_t *value) {
    if (!*pending) return false;
    *value=(uint8_t)*pending;
    *pending=0;
    return true;
}
static inline bool ext_frame16_finish(uint16_t *pending) {
    if (*pending && *pending!=EXT_FRAME16_VALID) return false;
    *pending=0;
    return true;
}
