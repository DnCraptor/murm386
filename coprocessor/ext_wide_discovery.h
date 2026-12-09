#pragma once
#include "ext_forward_plan.h"
#include "ext_wire.h"

/* Extended training is a separate phase, AFTER the legacy link has agreed
 * to enter it. These messages are not part of r23 discovery. The physical
 * trainer must supply exactly 16 data samples with checked framing and
 * a bounded timeout. No wide operational link is selected here. */
enum { EXT_WIDE_VERSION = 1, EXT_WIDE_OFFER = 1, EXT_WIDE_RESULT = 2,
       EXT_WIDE_CONTROL_BYTES = 14, EXT_WIDE_SAMPLES = 16 };
typedef struct {
    uint16_t token;
    ext_fwd_mask_t offered, accepted, conflict;
    uint8_t kind;
} ext_wide_control;

/* A wiring allowlist is mandatory. In particular the M1 -> M2 test
 * bench must not drive EXT16 (3V3 on M2), even during discovery. */
enum { EXT_WIDE_M1_M2_BENCH = 0x003f };
static inline ext_fwd_mask_t ext_wide_offer_mask(enum ext_fwd_role role,
        bool rp2350b, ext_fwd_mask_t wired) {
    if (role != EXT_FWD_M1_HOST && role != EXT_FWD_M2_HOST) return 0;
    return wired & ext_fwd_mapped(role, rp2350b);
}

static inline bool ext_wide_control_valid(const ext_wide_control *c) {
    if (!c || !(c->offered & EXT_FWD_BIT(EXT_FWD_8)) ||
        (c->offered & ~EXT_FWD_ALL) ||
        ((c->accepted | c->conflict) & ~c->offered) ||
        (c->accepted & c->conflict)) return false;
    return c->kind == EXT_WIDE_RESULT ||
        (c->kind == EXT_WIDE_OFFER && !c->accepted && !c->conflict);
}
static inline uint16_t ext_wide_control_crc(const uint8_t *p) {
    uint16_t crc = 0xffffu;
    for (unsigned i = 0; i < EXT_WIDE_CONTROL_BYTES - 2; ++i)
        crc = ext_wire_crc_step(crc, p[i]);
    return crc;
}
static inline bool ext_wide_encode(uint8_t *out, const ext_wide_control *c) {
    if (!out || !ext_wide_control_valid(c)) return false;
    out[0] = 0x57; out[1] = 0xa9; out[2] = EXT_WIDE_VERSION;
    out[3] = c->kind;
    ext_put16(out+4, c->token);
    ext_put16(out+6, c->offered);
    ext_put16(out+8, c->accepted);
    ext_put16(out+10, c->conflict);
    ext_put16(out+12, ext_wide_control_crc(out));
    return true;
}
static inline bool ext_wide_decode(ext_wide_control *out, const uint8_t *p,
                                   unsigned len) {
    if (!out || !p || len != EXT_WIDE_CONTROL_BYTES || p[0] != 0x57 ||
        p[1] != 0xa9 || p[2] != EXT_WIDE_VERSION ||
        ext_get16(p+12) != ext_wide_control_crc(p)) return false;
    ext_wide_control c = { .token = ext_get16(p+4),
        .offered = ext_get16(p+6), .accepted = ext_get16(p+8),
        .conflict = ext_get16(p+10), .kind = p[3] };
    if (!ext_wide_control_valid(&c)) return false;
    *out = c;
    return true;
}
static inline bool ext_wide_matches(const ext_wide_control *offer,
                                    const ext_wide_control *result) {
    return ext_wide_control_valid(offer) && ext_wide_control_valid(result) &&
        offer->kind == EXT_WIDE_OFFER && result->kind == EXT_WIDE_RESULT &&
        offer->token == result->token && offer->offered == result->offered;
}

/* Nonzero rows of a 16 x 16 Walsh matrix. Each signature is balanced;
 * every pair differs at eight positions, also after token polarity or
 * cyclic phase changes. Unlike a broadcast UART probe, every contact
 * carries a different pattern. Token is a correlation ID, not security. */
static inline bool ext_wide_level(unsigned lane, unsigned sample, uint16_t token) {
    if (lane >= EXT_FWD_COUNT) return false;
    unsigned x = (lane + 1u) & ((sample + (token & 15u)) & 15u);
    x ^= x >> 2; x ^= x >> 1;
    return ((x ^ (token >> lane)) & 1u) != 0;
}
static inline uint16_t ext_wide_signature(unsigned lane, uint16_t token) {
    uint16_t signature = 0;
    for (unsigned i = 0; i < EXT_WIDE_SAMPLES; ++i)
        if (ext_wide_level(lane, i, token)) signature |= (uint16_t)(1u << i);
    return signature;
}
static inline uint32_t ext_wide_gpio_mask(enum ext_fwd_role role, bool rp2350b,
                                          ext_fwd_mask_t lanes) {
    uint32_t result = 0;
    for (unsigned i = 0; i < EXT_FWD_COUNT; ++i) {
        if (!(lanes & EXT_FWD_BIT(i))) continue;
        int pin = ext_fwd_gpio(role, rp2350b, i);
        if (pin >= 0) result |= UINT32_C(1) << pin;
    }
    return result;
}
/* Produce a physical GPIO symbol, not a logical lane mask. The caller
 * must configure output enables using ONLY its checked offer mask. */
static inline bool ext_wide_tx_symbol(enum ext_fwd_role role, bool rp2350b,
        ext_fwd_mask_t wired, ext_fwd_mask_t offered, uint16_t token,
        unsigned sample, uint32_t *word) {
    if (!word || sample >= EXT_WIDE_SAMPLES || !offered ||
        (offered & ~ext_wide_offer_mask(role, rp2350b, wired))) return false;
    uint32_t pins = 0;
    for (unsigned i = 0; i < EXT_FWD_COUNT; ++i)
        if ((offered & EXT_FWD_BIT(i)) && ext_wide_level(i, sample, token))
            pins |= UINT32_C(1) << ext_fwd_gpio(role, rp2350b, i);
    *word = pins;
    return true;
}

/* Accumulate signatures as PIO samples arrive. No full sample buffer.
 * Input may be a rotated 8/16/24/32-bit PIO window, aligned to bit 0. */
typedef struct {
    uint16_t observed[EXT_FWD_COUNT];
    ext_fwd_mask_t mapped;
    uint8_t pos[EXT_FWD_COUNT], samples;
} ext_wide_rx;
static inline bool ext_wide_rx_init(ext_wide_rx *rx, enum ext_fwd_role role,
        bool rp2350b, unsigned base, unsigned width) {
    if (!rx || role != EXT_FWD_M2_TEST_SLAVE) return false;
    ext_fwd_mask_t mapped = ext_fwd_mapped(role, rp2350b);
    if (!ext_fwd_window_fits(role, rp2350b, mapped, base, width)) return false;
    *rx = (ext_wide_rx){ .mapped = mapped };
    for (unsigned i = 0; i < EXT_FWD_COUNT; ++i)
        if (mapped & EXT_FWD_BIT(i))
            rx->pos[i] = (uint8_t)(((unsigned)ext_fwd_gpio(role, rp2350b, i) + 32u - base) & 31u);
    return true;
}
static inline bool ext_wide_rx_sample(ext_wide_rx *rx, uint32_t word) {
    if (!rx || rx->samples >= EXT_WIDE_SAMPLES) return false;
    for (unsigned i = 0; i < EXT_FWD_COUNT; ++i)
        if ((rx->mapped & EXT_FWD_BIT(i)) && (word & (UINT32_C(1) << rx->pos[i])))
            rx->observed[i] |= (uint16_t)(1u << rx->samples);
    ++rx->samples;
    return true;
}
/* Only exact signatures qualify. A signature on the wrong mapped input
 * invalidates its source as well (including a source shorted onto an
 * unoffered input). Wired-OR/AND mixtures fail exact comparison. This
 * detects digital aliasing, not all electrical faults. */
static inline bool ext_wide_rx_result(const ext_wide_rx *rx,
        const ext_wide_control *offer, ext_wide_control *result) {
    if (!rx || rx->samples != EXT_WIDE_SAMPLES || !result ||
        !ext_wide_control_valid(offer) || offer->kind != EXT_WIDE_OFFER) return false;
    ext_wide_control r = { .kind = EXT_WIDE_RESULT, .token = offer->token,
        .offered = offer->offered };
    uint16_t expected[EXT_FWD_COUNT];
    for (unsigned j = 0; j < EXT_FWD_COUNT; ++j)
        expected[j] = ext_wide_signature(j, offer->token);
    for (unsigned i = 0; i < EXT_FWD_COUNT; ++i) {
        if (!(rx->mapped & EXT_FWD_BIT(i))) continue;
        for (unsigned j = 0; j < EXT_FWD_COUNT; ++j) {
            if (!(offer->offered & EXT_FWD_BIT(j)) ||
                rx->observed[i] != expected[j]) continue;
            if (i == j) r.accepted |= EXT_FWD_BIT(j);
            else r.conflict |= (EXT_FWD_BIT(i) | EXT_FWD_BIT(j)) & offer->offered;
        }
    }
    r.accepted &= (ext_fwd_mask_t)~r.conflict;
    *result = r;
    return true;
}
