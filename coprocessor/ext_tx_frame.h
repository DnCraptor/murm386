#pragma once
#include "ext_wire.h"

/* The existing HOST PIO consumes one word per byte for every mask.
 * Encode the complete request before starting DMA. HELLO and discovery
 * retain their byte-oriented transmit path. */
enum { EXT_TX_REQUEST_WORDS = EXT_RPC_FRAME + 4u };
static inline size_t ext_tx_request_words(uint32_t out[EXT_TX_REQUEST_WORDS],
        const uint32_t table[256], const uint8_t *request, size_t n, uint16_t crc) {
    if (n < EXT_RPC_HEADER || n > EXT_RPC_FRAME) return 0;
    out[0] = table[EXT_WIRE_SYNC0];
    out[1] = table[EXT_WIRE_SYNC1];
    for (size_t i = 0; i < n; ++i) out[2 + i] = table[request[i]];
    out[2 + n] = table[(uint8_t)crc];
    out[3 + n] = table[crc >> 8];
    return n + 4;
}
