#pragma once
#include "ext_wire.h"

/* Narrow-mask HOST PIO consumes one FIFO word per byte.
 * Encode the complete request before starting DMA; the full-width
 * two-byte variant is below. */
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

/* Full forward mask: two logical bytes per FIFO word, little endian,
 * inverted. The final odd byte is paired with a zero pad after the CRC. */
static inline size_t ext_tx_request_words16(uint32_t out[EXT_TX_REQUEST_WORDS],
        const uint8_t *request, size_t n, uint16_t crc) {
    if (n < EXT_RPC_HEADER || n > EXT_RPC_FRAME) return 0;
    size_t k=0, i=0;
    out[k++]=(uint16_t)~(EXT_WIRE_SYNC0 | (EXT_WIRE_SYNC1<<8));
    for (; i+1<n; i+=2)
        out[k++]=(uint16_t)~(request[i] | ((uint16_t)request[i+1]<<8));
    if (i<n) {
        out[k++]=(uint16_t)~(request[i] | ((uint16_t)(uint8_t)crc<<8));
        out[k++]=(uint16_t)~(crc>>8);
    } else out[k++]=(uint16_t)~crc;
    return k;
}
