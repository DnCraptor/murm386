#pragma once
#include "ext_rpc.h"
#include <stdbool.h>

/* Transport envelopes, independent of the electrical bus. */
enum { EXT_WIRE_SYNC0 = 0xa5, EXT_WIRE_SYNC1 = 0x5a,
       EXT_WIRE_HELLO0 = 0x96, EXT_WIRE_HELLO1 = 0x69,
       EXT_WIRE_READY0 = 0xc3, EXT_WIRE_READY1 = 0x3c,
       EXT_WIRE_OK = 0, EXT_WIRE_BAD_CRC = 1, EXT_WIRE_REJECT = 2 };
enum { EXT_WIRE_TEST_ECHO = 0x01, EXT_WIRE_TEST_CLOSE = 0x02,
       EXT_WIRE_SESSION_BEGIN = 0x03, EXT_WIRE_SESSION_QUERY = 0x04,
       EXT_WIRE_SESSION_RESULT = 0x05, EXT_WIRE_TEST_BUILD = 0x06 };
#define EXT_LINK_REVISION 22u /* recoverable guest RPC; physical r21 framing */
enum { EXT_LINK_BUILD_BYTES = 11 };
/* SLAVE-side wire failure, captured before rediscovery. */
enum { EXT_SLAVE_SYNC = 1, EXT_SLAVE_HEADER, EXT_SLAVE_LENGTH,
       EXT_SLAVE_BODY, EXT_SLAVE_CRC_READ, EXT_SLAVE_CRC_BAD,
       EXT_SLAVE_REJECT, EXT_SLAVE_SEND, EXT_SLAVE_HELLO };
typedef struct {
    bool (*send)(void *ctx, uint8_t value);
    bool (*receive)(void *ctx, uint8_t *value);
    /* Optional physical envelope alignment, not covered by RPC CRC. */
    bool (*finish_tx)(void *ctx);
    bool (*finish_rx)(void *ctx);
    /* Optional two-byte operations, low byte first. Must also support
     * narrow masks and unaligned calls without inserting padding. */
    bool (*send16)(void *ctx, uint16_t value);
    bool (*receive16)(void *ctx, uint16_t *value);
    /* Optional aligned blocks. n is nonzero and even, byte order unchanged.
     * TX updates CRC while sending. Failure is terminal: never retry.
     * Neither callback inserts padding or consumes bytes outside the block. */
    bool (*send_block_crc)(void *ctx, const uint8_t *p, size_t n, uint16_t *crc);
    bool (*receive_block)(void *ctx, uint8_t *p, size_t n);
} ext_wire_io;
typedef ext_rpc_status (*ext_wire_dispatch)(void *ctx, const uint8_t *req,
    size_t req_len, uint8_t *reply, size_t capacity, size_t *reply_len);
typedef struct {
    uint8_t request[EXT_RPC_FRAME], reply[EXT_RPC_FRAME];
} ext_wire_buffers;
/* The caller supplies separate buffers; no heap or permanent wire state. */
/* HELLO/READY confirms the selected physical link before RPC. */
bool ext_wire_hello(const ext_wire_io *io, void *bus);
bool ext_wire_accept(const ext_wire_io *io, void *bus);
bool ext_wire_host(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                   size_t request_len, size_t *reply_len);
/* Optional complete request transmitter: SYNC, request bytes, CRC LE.
 * Return only after all bytes have been handed to the physical transmitter.
 * The response must already be armed. No retry of a partial transmission. */
typedef bool (*ext_wire_request_tx)(void *bus, const uint8_t *request,
                                   size_t request_len, uint16_t crc);
bool ext_wire_host_tx(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                      size_t request_len, size_t *reply_len, ext_wire_request_tx tx);
bool ext_wire_slave(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                    ext_wire_dispatch dispatch, void *ctx);
/* Last host transaction failure: 0 success; 1..7 wire stage. */
unsigned ext_wire_host_error(void);
/* CRC-valid BAD_CRC response only, reset at each host transaction.
 * Packed bytes: first difference, expected, actual, differing-byte count.
 * 0: no report; FF: identical request; FE: lengths differ (A/B lengths). */
uint32_t ext_wire_host_crc_fault(void);
/* OR of XOR for all differing bytes in an equal-length CRC-valid report.
 * Zero for no report, a length mismatch, or identical request bytes. */
uint8_t ext_wire_host_crc_xor(void);
unsigned ext_wire_slave_error(void);
/* Shared inline fold for streaming CRC in the transport, without a table. */
static inline uint16_t ext_wire_crc_step(uint16_t crc, uint8_t value) {
    uint32_t x = (crc >> 8) ^ value;
    x ^= x >> 4;
    return (uint16_t)((crc << 8) ^ (x << 12) ^ (x << 5) ^ x);
}
uint16_t ext_wire_crc_byte(uint16_t crc, uint8_t value);
