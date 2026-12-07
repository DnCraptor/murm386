#pragma once
#include "ext_rpc.h"
#include <stdbool.h>

/* Transport envelopes, independent of the electrical bus. */
enum { EXT_WIRE_SYNC0 = 0xa5, EXT_WIRE_SYNC1 = 0x5a,
       EXT_WIRE_HELLO0 = 0x96, EXT_WIRE_HELLO1 = 0x69,
       EXT_WIRE_READY0 = 0xc3, EXT_WIRE_READY1 = 0x3c,
       EXT_WIRE_OK = 0, EXT_WIRE_BAD_CRC = 1, EXT_WIRE_REJECT = 2 };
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
/* A fresh HELLO/READY exchange precedes each transaction. */
bool ext_wire_hello(const ext_wire_io *io, void *bus);
bool ext_wire_accept(const ext_wire_io *io, void *bus);
bool ext_wire_host(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                   size_t request_len, size_t *reply_len);
bool ext_wire_slave(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                    ext_wire_dispatch dispatch, void *ctx);
uint16_t ext_wire_crc_byte(uint16_t crc, uint8_t value);
