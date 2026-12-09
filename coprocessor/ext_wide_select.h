#pragma once
#include "ext_wire.h"

/* SELECT remains four bytes. Standard r23 uses B7; B8 explicitly asks
 * a training-aware peer to enter the optional bench-only phase. */
static inline void ext_wide_select(uint8_t out[4], unsigned mask, bool train) {
    out[0] = train ? 0xb8u : 0xb7u;
    out[1] = (uint8_t)mask;
    ext_put16(out + 2, ext_wire_crc_step(ext_wire_crc_step(0xffffu, out[0]), out[1]));
}
static inline bool ext_wide_select_decode(const uint8_t in[4], bool *train) {
    if ((in[0] != 0xb7u && in[0] != 0xb8u) || in[1] > 15u || !(in[1] & 1u) ||
        ext_get16(in + 2) != ext_wire_crc_step(ext_wire_crc_step(0xffffu, in[0]), in[1]))
        return false;
    *train = in[0] == 0xb8u;
    return true;
}
