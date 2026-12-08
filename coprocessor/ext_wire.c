#include "ext_wire.h"

uint16_t ext_wire_crc_byte(uint16_t crc, uint8_t value) {
    // CCITT-FALSE, same polynomial, eight bits folded without a table.
    uint32_t x = (crc >> 8) ^ value;
    x ^= x >> 4;
    return (uint16_t)((crc << 8) ^ (x << 12) ^ (x << 5) ^ x);
}
static bool send(const ext_wire_io *io, void *bus, uint8_t b) {
    return io->send(bus, b);
}
static bool receive(const ext_wire_io *io, void *bus, uint8_t *b) {
    return io->receive(bus, b);
}
static bool finish_tx(const ext_wire_io *io, void *bus) {
    return !io->finish_tx || io->finish_tx(bus);
}
static bool finish_rx(const ext_wire_io *io, void *bus) {
    return !io->finish_rx || io->finish_rx(bus);
}
static bool receive_pair(const ext_wire_io *io, void *bus, uint8_t first, uint8_t second) {
    uint8_t a, b;
    return receive(io, bus, &a) && a == first && receive(io, bus, &b) && b == second;
}
bool ext_wire_hello(const ext_wire_io *io, void *bus) {
    return send(io, bus, EXT_WIRE_HELLO0) && send(io, bus, EXT_WIRE_HELLO1) &&
           receive_pair(io, bus, EXT_WIRE_READY0, EXT_WIRE_READY1);
}
bool ext_wire_accept(const ext_wire_io *io, void *bus) {
    return receive_pair(io, bus, EXT_WIRE_HELLO0, EXT_WIRE_HELLO1) &&
           send(io, bus, EXT_WIRE_READY0) && send(io, bus, EXT_WIRE_READY1);
}
static bool send_sync(const ext_wire_io *io, void *bus) {
    return send(io, bus, EXT_WIRE_SYNC0) && send(io, bus, EXT_WIRE_SYNC1);
}
static bool receive_sync(const ext_wire_io *io, void *bus) {
    uint8_t a, b;
    return receive(io, bus, &a) && a == EXT_WIRE_SYNC0 &&
           receive(io, bus, &b) && b == EXT_WIRE_SYNC1;
}
static bool send_crc(const ext_wire_io *io, void *bus, uint16_t crc) {
    return send(io, bus, (uint8_t)crc) && send(io, bus, (uint8_t)(crc >> 8));
}
static bool receive_crc(const ext_wire_io *io, void *bus, uint16_t *crc) {
    uint8_t lo, hi;
    if (!receive(io, bus, &lo) || !receive(io, bus, &hi)) return false;
    *crc = (uint16_t)lo | (uint16_t)hi << 8;
    return true;
}
/* Host-only diagnostic state is garbage-collected from the SLAVE image. */
static uint8_t host_error;
static uint32_t host_crc_fault;
static uint8_t host_crc_xor;
unsigned ext_wire_host_error(void) { return host_error; }
uint32_t ext_wire_host_crc_fault(void) { return host_crc_fault; }
uint8_t ext_wire_host_crc_xor(void) { return host_crc_xor; }

/* Only called after the returned error envelope has passed its own CRC. */
static uint32_t compare_bad_request(const ext_wire_buffers *b, size_t n, unsigned len) {
    if (n != len) return 0xfe000000u | ((uint32_t)n << 16) | ((uint32_t)len << 8);
    uint32_t first = 0xff000000u;
    unsigned count = 0;
    for (unsigned i = 0; i < n; ++i) {
        const uint8_t diff = b->request[i] ^ b->reply[i];
        if (!diff) continue;
        host_crc_xor |= diff;
        if (!count) first = ((uint32_t)i << 24) | ((uint32_t)b->request[i] << 16) |
                            ((uint32_t)b->reply[i] << 8);
        ++count;
    }
    return first | count;
}
bool ext_wire_host_tx(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                      size_t n, size_t *reply_len, ext_wire_request_tx tx) {
    *reply_len = 0;
    host_crc_fault = 0;
    host_crc_xor = 0;
    host_error = 1; // invalid request or send failure
    if (n < EXT_RPC_HEADER || n > EXT_RPC_FRAME || b->request[1] != n - EXT_RPC_HEADER ||
        (b->request[3] & ~EXT_RPC_EXPECT)) return false;
    uint16_t crc = 0xffffu;
    if (tx) {
        for (size_t i = 0; i < n; ++i) crc = ext_wire_crc_byte(crc, b->request[i]);
        if (!tx(bus, b->request, n, crc)) return false;
    } else {
        if (!send_sync(io, bus)) return false;
        for (size_t i = 0; i < n; ++i) {
            crc = ext_wire_crc_byte(crc, b->request[i]);
            if (!send(io, bus, b->request[i])) return false;
        }
        if (!send_crc(io, bus, crc)) return false;
    }
    if (!finish_tx(io, bus)) return false;
    host_error = 2; // reply sync: missing or wrong bytes
    if (!receive_sync(io, bus)) return false;
    host_error = 3; // reply status/length
    uint8_t status, len;
    if (!receive(io, bus, &status) || !receive(io, bus, &len) || len > EXT_RPC_FRAME)
        return false;
    host_error = 4; // reply body or CRC reception
    for (unsigned i = 0; i < len; ++i)
        if (!receive(io, bus, &b->reply[i])) return false;
    uint16_t got;
    if (!receive_crc(io, bus, &got) || !finish_rx(io, bus)) return false;
    // Drain the FIFO first; CRC calculation must not compete with RX.
    crc = ext_wire_crc_byte(ext_wire_crc_byte(0xffffu, status), len);
    for (unsigned i = 0; i < len; ++i) crc = ext_wire_crc_byte(crc, b->reply[i]);
    host_error = 5;
    if (got != crc) return false;
    host_error = 6;
    if (status == EXT_WIRE_BAD_CRC) host_crc_fault = compare_bad_request(b, n, len);
    if (status != EXT_WIRE_OK) return false;
    host_error = 7;
    if (b->request[3] & EXT_RPC_EXPECT) {
        if (len < EXT_RPC_HEADER || b->reply[1] != len - EXT_RPC_HEADER ||
            b->reply[0] != b->request[0] || b->reply[2] != b->request[2] ||
            (b->reply[3] & (EXT_RPC_EXPECT | EXT_RPC_RESPONSE | EXT_RPC_RESERVED_MASK)) != EXT_RPC_RESPONSE)
            return false;
    } else if (len) return false;
    *reply_len = len;
    host_error = 0;
    return true;
}
bool ext_wire_host(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                   size_t n, size_t *reply_len) {
    return ext_wire_host_tx(io, bus, b, n, reply_len, NULL);
}
static uint8_t slave_error;
unsigned ext_wire_slave_error(void) { return slave_error; }
bool ext_wire_slave(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                    ext_wire_dispatch dispatch, void *ctx) {
    slave_error = EXT_SLAVE_SYNC;
    if (!receive_sync(io, bus)) return false;
    uint16_t crc = 0xffffu;
    slave_error = EXT_SLAVE_HEADER;
    for (unsigned i = 0; i < EXT_RPC_HEADER; ++i)
        if (!receive(io, bus, &b->request[i])) return false;
    slave_error = EXT_SLAVE_LENGTH;
    if (b->request[1] > EXT_RPC_PAYLOAD) return false;
    size_t n = EXT_RPC_HEADER + b->request[1];
    slave_error = EXT_SLAVE_BODY;
    for (size_t i = EXT_RPC_HEADER; i < n; ++i)
        if (!receive(io, bus, &b->request[i])) return false;
    uint16_t got;
    slave_error = EXT_SLAVE_CRC_READ;
    if (!receive_crc(io, bus, &got) || !finish_rx(io, bus)) return false;
    for (size_t i = 0; i < n; ++i) crc = ext_wire_crc_byte(crc, b->request[i]);
    size_t reply_len = 0;
    const uint8_t *reply = b->reply;
    uint8_t status = EXT_WIRE_BAD_CRC;
    if (got == crc) {
        ext_rpc_status result = dispatch(ctx, b->request, n, b->reply, sizeof b->reply, &reply_len);
        status = (reply_len || result == EXT_RPC_OK) ? EXT_WIRE_OK : EXT_WIRE_REJECT;
        if (reply_len > EXT_RPC_FRAME) { status = EXT_WIRE_REJECT; reply_len = 0; }
    } else {
        /* Diagnostic error envelope: echo the actual received request,
         * never dispatch it. Reuse the existing request buffer. */
        reply = b->request;
        reply_len = n;
    }
    slave_error = EXT_SLAVE_SEND;
    if (!send_sync(io, bus) || !send(io, bus, status) || !send(io, bus, (uint8_t)reply_len))
        return false;
    crc = ext_wire_crc_byte(ext_wire_crc_byte(0xffffu, status), (uint8_t)reply_len);
    for (size_t i = 0; i < reply_len; ++i) {
        crc = ext_wire_crc_byte(crc, reply[i]);
        if (!send(io, bus, reply[i])) return false;
    }
    if (!send_crc(io, bus, crc) || !finish_tx(io, bus)) return false;
    slave_error = status == EXT_WIRE_OK ? 0 :
                  status == EXT_WIRE_BAD_CRC ? EXT_SLAVE_CRC_BAD : EXT_SLAVE_REJECT;
    return status == EXT_WIRE_OK;
}
