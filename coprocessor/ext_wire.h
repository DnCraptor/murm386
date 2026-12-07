#pragma once
#include "ext_rpc.h"
#include <stdbool.h>

/* Transport envelopes, independent of the electrical bus. */
enum { EXT_WIRE_SYNC0 = 0xa5, EXT_WIRE_SYNC1 = 0x5a,
       EXT_WIRE_HELLO0 = 0x96, EXT_WIRE_HELLO1 = 0x69,
       EXT_WIRE_READY0 = 0xc3, EXT_WIRE_READY1 = 0x3c,
       EXT_WIRE_OK = 0, EXT_WIRE_BAD_CRC = 1, EXT_WIRE_REJECT = 2 };
/* Codes 2..104 retain their original microseconds/bit meaning. Higher
 * codes select faster PIO rates. Rate negotiation itself uses SIO BASE. */
enum { EXT_WIRE_FAST_BIT_US = 2, EXT_WIRE_BASE_BIT_US = 104,
       EXT_WIRE_1M = 105, EXT_WIRE_2M, EXT_WIRE_4M, EXT_WIRE_6M,
       EXT_WIRE_8M, EXT_WIRE_12M, EXT_WIRE_16M,
       EXT_WIRE_18M, EXT_WIRE_20M, EXT_WIRE_24M, EXT_WIRE_28M,
       EXT_WIRE_32M, EXT_WIRE_36M, EXT_WIRE_42M, EXT_WIRE_48M,
       EXT_WIRE_56M, EXT_WIRE_60M, EXT_WIRE_63M,
       EXT_WIRE_MAX_RATE = EXT_WIRE_63M,
       EXT_WIRE_TEST_ECHO = 0x01, EXT_WIRE_TEST_CLOSE = 0x02,
       EXT_WIRE_TEST_LANE = 0x03, EXT_WIRE_TEST_WIDEN = 0x04,
       EXT_WIRE_TEST_REVERSE = 0x05, EXT_WIRE_TEST_BUILD = 0x06 };
#ifndef EXT_BUILD_ID
#define EXT_BUILD_ID 0u /* native test builds without CMake */
#endif
uint32_t ext_wire_baud(uint8_t rate);
typedef struct {
    bool (*send)(void *ctx, uint8_t value);
    bool (*receive)(void *ctx, uint8_t *value);
} ext_wire_io;
typedef ext_rpc_status (*ext_wire_dispatch)(void *ctx, const uint8_t *req,
    size_t req_len, uint8_t *reply, size_t capacity, size_t *reply_len);
typedef struct {
    uint8_t request[EXT_RPC_FRAME], reply[EXT_RPC_FRAME];
} ext_wire_buffers;
/* The caller supplies separate buffers; no heap or permanent wire state. */
/* A fresh HELLO/READY and rate exchange precedes each session. */
bool ext_wire_hello(const ext_wire_io *io, void *bus);
bool ext_wire_accept(const ext_wire_io *io, void *bus);
/* Request/echo of two directional bit periods, protected by CRC16.
 * The caller changes the physical rate only after success. */
bool ext_wire_rate_host(const ext_wire_io *io, void *bus, uint8_t h2s, uint8_t s2h);
bool ext_wire_rate_slave(const ext_wire_io *io, void *bus, uint8_t *h2s, uint8_t *s2h);
bool ext_wire_host(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                   size_t request_len, size_t *reply_len);
bool ext_wire_slave(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                    ext_wire_dispatch dispatch, void *ctx);
/* Last host transaction failure: 0 success; 1..7 wire stage. */
unsigned ext_wire_host_error(void);
uint16_t ext_wire_crc_byte(uint16_t crc, uint8_t value);
