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
/* Control record: marker, HOST->SLAVE period, SLAVE->HOST period, CRC16.
 * Echo the exact record at the discovery rate before changing either rate. */
uint32_t ext_wire_baud(uint8_t rate) {
    static const uint32_t fast[] = {
        1000000u, 2000000u, 4000000u, 6000000u, 8000000u, 12000000u, 16000000u,
        18000000u, 20000000u, 24000000u, 28000000u, 32000000u, 36000000u,
        42000000u, 48000000u, 56000000u, 60000000u, 63000000u
    };
    if (rate >= EXT_WIRE_FAST_BIT_US && rate <= EXT_WIRE_BASE_BIT_US)
        return 1000000u / rate;
    if (rate >= EXT_WIRE_1M && rate <= EXT_WIRE_MAX_RATE)
        return fast[rate - EXT_WIRE_1M];
    return 0;
}
static bool rate_valid(uint8_t rate) {
    return rate >= EXT_WIRE_FAST_BIT_US && rate <= EXT_WIRE_MAX_RATE;
}
static uint16_t rate_crc(uint8_t h2s, uint8_t s2h) {
    return ext_wire_crc_byte(ext_wire_crc_byte(ext_wire_crc_byte(0xffffu, 0xd2), h2s), s2h);
}
static bool rate_send(const ext_wire_io *io, void *bus, uint8_t h2s, uint8_t s2h) {
    return send(io, bus, 0xd2) && send(io, bus, h2s) && send(io, bus, s2h) &&
           send_crc(io, bus, rate_crc(h2s, s2h));
}
static bool rate_receive(const ext_wire_io *io, void *bus, uint8_t *h2s, uint8_t *s2h) {
    uint8_t marker;
    uint16_t crc;
    return receive(io, bus, &marker) && marker == 0xd2 &&
           receive(io, bus, h2s) && receive(io, bus, s2h) &&
           receive_crc(io, bus, &crc) && rate_valid(*h2s) && rate_valid(*s2h) &&
           crc == rate_crc(*h2s, *s2h);
}
bool ext_wire_rate_host(const ext_wire_io *io, void *bus, uint8_t h2s, uint8_t s2h) {
    uint8_t a, b;
    return rate_valid(h2s) && rate_valid(s2h) && rate_send(io, bus, h2s, s2h) &&
           rate_receive(io, bus, &a, &b) && a == h2s && b == s2h;
}
bool ext_wire_rate_slave(const ext_wire_io *io, void *bus, uint8_t *h2s, uint8_t *s2h) {
    uint8_t a, b;
    if (!rate_receive(io, bus, &a, &b) || !rate_send(io, bus, a, b)) return false;
    *h2s = a; *s2h = b;
    return true;
}
/* Host-only diagnostic state is garbage-collected from the SLAVE image. */
static uint8_t host_error;
unsigned ext_wire_host_error(void) { return host_error; }
bool ext_wire_host(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                   size_t n, size_t *reply_len) {
    *reply_len = 0;
    host_error = 1; // invalid request or send failure
    if (n < EXT_RPC_HEADER || n > EXT_RPC_FRAME || b->request[1] != n - EXT_RPC_HEADER ||
        (b->request[3] & ~EXT_RPC_EXPECT)) return false;
    if (!send_sync(io, bus)) return false;
    uint16_t crc = 0xffffu;
    for (size_t i = 0; i < n; ++i) {
        crc = ext_wire_crc_byte(crc, b->request[i]);
        if (!send(io, bus, b->request[i])) return false;
    }
    if (!send_crc(io, bus, crc)) return false;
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
    if (!receive_crc(io, bus, &got)) return false;
    // Drain the FIFO first; CRC calculation must not compete with RX.
    crc = ext_wire_crc_byte(ext_wire_crc_byte(0xffffu, status), len);
    for (unsigned i = 0; i < len; ++i) crc = ext_wire_crc_byte(crc, b->reply[i]);
    host_error = 5;
    if (got != crc) return false;
    host_error = 6;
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
bool ext_wire_slave(const ext_wire_io *io, void *bus, ext_wire_buffers *b,
                    ext_wire_dispatch dispatch, void *ctx) {
    if (!receive_sync(io, bus)) return false;
    uint16_t crc = 0xffffu;
    for (unsigned i = 0; i < EXT_RPC_HEADER; ++i)
        if (!receive(io, bus, &b->request[i])) return false;
    if (b->request[1] > EXT_RPC_PAYLOAD) return false;
    size_t n = EXT_RPC_HEADER + b->request[1];
    for (size_t i = EXT_RPC_HEADER; i < n; ++i)
        if (!receive(io, bus, &b->request[i])) return false;
    uint16_t got;
    if (!receive_crc(io, bus, &got)) return false;
    for (size_t i = 0; i < n; ++i) crc = ext_wire_crc_byte(crc, b->request[i]);
    size_t reply_len = 0;
    uint8_t status = EXT_WIRE_BAD_CRC;
    if (got == crc) {
        ext_rpc_status result = dispatch(ctx, b->request, n, b->reply, sizeof b->reply, &reply_len);
        status = (reply_len || result == EXT_RPC_OK) ? EXT_WIRE_OK : EXT_WIRE_REJECT;
        if (reply_len > EXT_RPC_FRAME) { status = EXT_WIRE_REJECT; reply_len = 0; }
    }
    if (!send_sync(io, bus) || !send(io, bus, status) || !send(io, bus, (uint8_t)reply_len))
        return false;
    crc = ext_wire_crc_byte(ext_wire_crc_byte(0xffffu, status), (uint8_t)reply_len);
    for (size_t i = 0; i < reply_len; ++i) {
        crc = ext_wire_crc_byte(crc, b->reply[i]);
        if (!send(io, bus, b->reply[i])) return false;
    }
    return send_crc(io, bus, crc) && status == EXT_WIRE_OK;
}
