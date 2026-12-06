#pragma once
#include <stddef.h>
#include <stdint.h>

/* Transport-independent message ABI. One complete message per dispatch.
 * All integers are little endian, independent of alignment and CPU ABI. */
enum {
    EXT_RPC_VERSION = 2, EXT_RPC_HEADER = 4, EXT_RPC_PAYLOAD = 128,
    EXT_RPC_FRAME = EXT_RPC_HEADER + EXT_RPC_PAYLOAD,
    EXT_RPC_EXPECT = 1, EXT_RPC_RESPONSE = 2,
    EXT_RPC_STATUS_SHIFT = 2, EXT_RPC_STATUS_MASK = 0x1c,
    EXT_RPC_RESERVED_MASK = 0xe0
};
typedef enum {
    EXT_RPC_OK = 0, EXT_RPC_BAD_FRAME = 1, EXT_RPC_NO_FUNCTION = 2,
    EXT_RPC_BAD_LENGTH = 3, EXT_RPC_BAD_ARGUMENT = 4,
    EXT_RPC_REPLY_REQUIRED = 5, EXT_RPC_NO_SPACE = 6
} ext_rpc_status;

typedef ext_rpc_status (*ext_rpc_handler)(void *ctx, const uint8_t *in,
    size_t len, uint8_t *out, size_t *out_len);
typedef struct {
    uint8_t function;
    uint8_t min_len, max_len, max_reply;
    ext_rpc_handler call;
} ext_rpc_entry;

static inline uint16_t ext_get16(const uint8_t *p) {
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}
static inline uint32_t ext_get24(const uint8_t *p) {
    return (uint32_t)ext_get16(p) | (uint32_t)p[2] << 16;
}
static inline uint32_t ext_get32(const uint8_t *p) {
    return (uint32_t)ext_get16(p) | (uint32_t)ext_get16(p + 2) << 16;
}
static inline void ext_put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static inline void ext_put24(uint8_t *p, uint32_t v) {
    ext_put16(p, (uint16_t)v); p[2] = (uint8_t)(v >> 16);
}
static inline void ext_put32(uint8_t *p, uint32_t v) {
    ext_put16(p, (uint16_t)v); ext_put16(p + 2, (uint16_t)(v >> 16));
}
static inline void ext_rpc_header(uint8_t *p, uint8_t fn, uint8_t len,
                                  uint8_t tag, uint8_t flags, uint8_t status) {
    p[0] = fn; p[1] = len; p[2] = tag;
    p[3] = flags | (status << EXT_RPC_STATUS_SHIFT);
}

/* Request/reply buffers must not overlap. No storage is owned by RPC.
 * max_reply reserves space before executing any handler (including reads
 * with side effects). Read functions require EXPECT. With EXPECT, valid
 * requests get a response even on handler/dispatch errors. Bad envelopes
 * or insufficient reply space return a local error, with no execution.
 * Without EXPECT, successful or failed writes produce no wire response.
 * The caller serializes dispatch and retains buffers until transfer ends. */
ext_rpc_status ext_rpc_dispatch(const ext_rpc_entry *table, size_t count,
    void *ctx, const uint8_t *request, size_t request_len,
    uint8_t *reply, size_t reply_capacity, size_t *reply_len);
