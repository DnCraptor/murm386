#pragma once
#include "ext_forward_plan.h"
#include "ext_discovery.h"
#include <string.h>

/* r24: the forward mask is a contact-ID mask, not a GPIO mask. The
 * present M1->M2 bench has only these six safe, direct connections.
 * In particular never drive M1 EXT16 against M2's 3V3 pin. */
enum { EXT_FWD_BENCH = 0x003f, EXT_FWD_REPLY_BYTES = 12 };
static inline unsigned ext_fwd_width(ext_fwd_mask_t mask) {
    return (unsigned)__builtin_popcount((unsigned)mask);
}
static inline ext_fwd_mask_t ext_fwd_usable(ext_fwd_mask_t mask) {
    mask &= EXT_FWD_BENCH;
    /* The extended data path is pair-framed (4..6 lanes). With fewer
     * usable lanes use the established narrow legacy codec, not a
     * larger RX DMA reservation. */
    return ext_fwd_width(mask) >= 4 ? mask : mask & EXT_FWD_LEGACY;
}
static inline bool ext_fwd_extended(ext_fwd_mask_t mask) {
    return (mask & ~EXT_FWD_LEGACY) != 0;
}
static inline unsigned ext_fwd_symbols(ext_fwd_mask_t mask) {
    unsigned w = ext_fwd_width(mask);
    if (!w) return 0;
    return ((w >= 4 ? 16u : 8u) + w - 1u) / w;
}
static inline unsigned ext_fwd_best(const ext_fwd_mask_t masks[3]) {
    unsigned best = EXT_RATE_COUNT;
    for (unsigned i = 0; i < EXT_RATE_COUNT; ++i) {
        if (!masks[i] || ext_fwd_usable(masks[i]) != masks[i]) continue;
        unsigned bytes = ext_fwd_width(masks[i]) >= 4 ? 2u : 1u;
        if (best == EXT_RATE_COUNT ||
            (uint64_t)ext_discovery_baud(i) * bytes * (4u + ext_fwd_symbols(masks[best])) >
            (uint64_t)ext_discovery_baud(best) * (ext_fwd_width(masks[best]) >= 4 ? 2u : 1u) *
                (4u + ext_fwd_symbols(masks[i]))) best = i;
    }
    return best;
}
static inline void ext_fwd_reject_trial(unsigned *offered, unsigned *probe_mask,
        bool *resuming, unsigned selected) {
    if (*resuming) {
        *resuming = false;
        *offered = 7;
        *probe_mask = EXT_FWD_BENCH;
    }
    if (selected >= EXT_RATE_COUNT) return;
    *offered &= ~(1u << selected);
    if (*offered) return;
    *offered = 7;
    *probe_mask = (*probe_mask & ~EXT_FWD_LEGACY) ? EXT_FWD_LEGACY :
        *probe_mask == EXT_FWD_LEGACY ? 12u : *probe_mask == 12u ? 8u : EXT_FWD_BENCH;
}

/* One qualification budget per baud. Unanswered discovery does not spend
 * it. Keep the winning phase across disconnects, clear only failures. */
enum { EXT_FWD_PHASE_COUNT = 3, EXT_FWD_ATTEMPTS = 3 };
typedef struct {
    uint8_t phase[EXT_RATE_COUNT], failures[EXT_RATE_COUNT];
} ext_fwd_retry;
static inline void ext_fwd_retry_clear(ext_fwd_retry *retry) {
    memset(retry->failures,0,sizeof retry->failures);
}
static inline void ext_fwd_retry_failure(ext_fwd_retry *retry,
        unsigned *offered,unsigned *probe_mask,unsigned *return_limit,
        bool *resuming,unsigned selected,unsigned actual_return) {
    if(selected>=EXT_RATE_COUNT) return;
    retry->phase[selected]=(retry->phase[selected]+1u)%EXT_FWD_PHASE_COUNT;
    if(++retry->failures[selected]<EXT_FWD_ATTEMPTS) return;
    ext_fwd_retry_clear(retry);
    if(actual_return!=1) {
        *return_limit=1;
        return;
    }
    *return_limit=15;
    ext_fwd_reject_trial(offered,probe_mask,resuming,selected);
}
/* Phase is carried by the existing poll suffix and echoed in the
 * CRC-protected discovery reply (rate in bits 0..1, phase in bits 2..3).
 * No additional handshake. Phase 0 is the nominal r24 sample point. */
static inline unsigned ext_fwd_rate_phase(unsigned rate,unsigned phase) {
    return rate | (phase<<2);
}
static inline unsigned ext_fwd_phase_delay(unsigned phase) {
    return phase==1 ? 9u : phase==2 ? 11u : 10u;
}
static inline uint8_t ext_fwd_poll_byte(unsigned rate,unsigned pos,unsigned phase) {
    unsigned suffix=0x70u+rate+EXT_RATE_COUNT*phase;
    return pos<6 ? ext_poll_byte(rate,pos) : pos==6 ? (uint8_t)suffix : (uint8_t)~suffix;
}
/* Return phase+1 only after a complete poll; 0 means incomplete/invalid.
 * State 7..9 remembers the phase from the penultimate byte. */
static inline unsigned ext_fwd_poll_feed(unsigned rate,uint8_t *pos,uint32_t word) {
    if(word>>31) {*pos=0;return 0;}
    uint8_t v=(uint8_t)~(word>>23);
    if(*pos<6 && v==ext_poll_byte(rate,*pos)) {
        ++*pos;
        return 0;
    }
    if(*pos==6) {
        for(unsigned p=0;p<EXT_FWD_PHASE_COUNT;++p)
            if(v==ext_fwd_poll_byte(rate,6,p)) {
                *pos=(uint8_t)(7u+p);
                return 0;
            }
    } else if(*pos>=7 && *pos<7+EXT_FWD_PHASE_COUNT) {
        unsigned p=*pos-7u;
        if(v==ext_fwd_poll_byte(rate,7,p)) {
            *pos=0;
            return p+1;
        }
    }
    *pos=v==ext_poll_byte(rate,0)?1:0;
    return 0;
}

/* Discovery reply still uses the four original return wires and the
 * existing inverted UART waveform, but carries three LE16 forward masks.
 * The revision byte rejects r23 replies before operational data mode. */
static inline void ext_fwd_reply(uint8_t out[EXT_FWD_REPLY_BYTES],
        const ext_fwd_mask_t masks[3], unsigned rate_phase) {
    out[0] = 0xc3; out[1] = 0x3c;
    for (unsigned i = 0; i < 3; ++i) ext_put16(out + 2 + 2*i, masks[i]);
    out[8] = (uint8_t)rate_phase; out[9] = EXT_LINK_REVISION;
    uint16_t crc = 0xffff;
    for (unsigned i = 0; i < 10; ++i) crc = ext_wire_crc_step(crc, out[i]);
    ext_put16(out+10, crc);
}
static inline bool ext_fwd_reply_valid(const uint8_t in[EXT_FWD_REPLY_BYTES],
        unsigned rate_phase, unsigned offered, ext_fwd_mask_t forward_mask) {
    unsigned rate=rate_phase&3u;
    if (in[0] != 0xc3 || in[1] != 0x3c || in[8] != rate_phase || in[9] != EXT_LINK_REVISION ||
        (rate_phase>>2)>=EXT_FWD_PHASE_COUNT || rate >= EXT_RATE_COUNT ||
        !(offered & (1u << rate))) return false;
    ext_fwd_mask_t masks[3];
    for (unsigned i = 0; i < 3; ++i) {
        masks[i] = ext_get16(in+2+2*i);
        if ((masks[i] & ~forward_mask) || ext_fwd_usable(masks[i]) != masks[i] ||
            (!(offered & (1u << i)) && masks[i])) return false;
    }
    if (ext_fwd_best(masks) != rate) return false;
    uint16_t crc = 0xffff;
    for (unsigned i = 0; i < 10; ++i) crc = ext_wire_crc_step(crc, in[i]);
    return ext_get16(in+10) == crc;
}
typedef struct {
    uint8_t bytes[4][EXT_FWD_REPLY_BYTES], canonical[4][EXT_FWD_REPLY_BYTES];
    uint8_t pos[4], hits[4];
} ext_fwd_return_probe;
static inline void ext_fwd_return_feed(ext_fwd_return_probe *p, unsigned lane,
        uint32_t word, unsigned rate_phase, unsigned offered, ext_fwd_mask_t forward_mask) {
    if (word >> 31) { p->pos[lane] = 0; return; }
    unsigned v = (uint8_t)~(word >> 23), pos = p->pos[lane];
    if (!pos && v != 0xc3) return;
    p->bytes[lane][pos++] = (uint8_t)v;
    p->pos[lane] = pos == EXT_FWD_REPLY_BYTES ? 0 : (uint8_t)pos;
    if (pos != EXT_FWD_REPLY_BYTES) return;
    const uint8_t *b = p->bytes[lane];
    if (!ext_fwd_reply_valid(b, rate_phase, offered, forward_mask)) return;
    if (!p->hits[lane] || memcmp(b,p->canonical[lane],EXT_FWD_REPLY_BYTES)) {
        memcpy(p->canonical[lane],b,EXT_FWD_REPLY_BYTES); p->hits[lane] = 1;
    } else if (p->hits[lane] < EXT_PROBE_REQUIRED) ++p->hits[lane];
}
static inline unsigned ext_fwd_return_detected(const ext_fwd_return_probe *p) {
    if (p->hits[0] < EXT_PROBE_REQUIRED) return 0;
    unsigned mask = 1;
    for (unsigned lane = 1; lane < 4; ++lane)
        if (p->hits[lane] >= EXT_PROBE_REQUIRED &&
            !memcmp(p->canonical[0],p->canonical[lane],EXT_FWD_REPLY_BYTES)) mask |= 1u << lane;
    return mask;
}
/* Nine full GPIO snapshots: data bits 0..7 and STOP. GPIO numbers are
 * physical, so discovery observes GP0/1/8/20/21/26/27/28 at once. */
static inline uint32_t ext_fwd_probe_word(const uint32_t words[9], unsigned pin) {
    uint32_t word = 0;
    for (unsigned i = 0; i < 9; ++i) word |= ((words[i] >> pin) & 1u) << (23u+i);
    return word;
}
/* Same preloaded two-symbol-per-word transmitter as the return probe,
 * but with M1 GPIO14..21 (bench only GPIO14..19) as the OUT window. */
static inline uint32_t ext_fwd_probe_pair(uint16_t lanes,uint8_t value,unsigned pair) {
    uint32_t result = 0;
    for (unsigned j = 0; j < 2; ++j) {
        unsigned s = 2u*pair+j;
        if (!s || (s <= 8 && (((uint8_t)~value) >> (s-1u) & 1u)))
            result |= (uint32_t)lanes << (16u*j);
    }
    return result;
}
/* M1 TX: one word contains 3 or 4 eight-bit physical samples, LSB first.
 * The original four-line frame still uses the original nibble codec. */
static inline uint32_t ext_fwd_pack_pair(ext_fwd_mask_t mask, uint16_t value) {
    uint32_t v = (uint16_t)~value;
    if (mask == 31u) return (v & 31u) | ((v & 0x3e0u) << 3) |
        ((v & 0x7c00u) << 6) | ((v & 0x8000u) << 9);
    if (mask == 63u) return (v & 63u) | ((v & 0xfc0u) << 2) | ((v & 0xf000u) << 4);
    unsigned w = ext_fwd_width(mask), n = ext_fwd_symbols(mask);
    uint32_t result = 0;
    for (unsigned s = 0; s < n; ++s) {
        unsigned k = 0;
        for (unsigned lane = 0; lane < 6; ++lane) if (mask & (1u << lane))
            result |= ((v >> (s*w+k++)) & 1u) << (8u*s+lane);
    }
    return result;
}
/* M2 RX window wraps GP20..31, GP0..3. Two samples per DMA word;
 * the last word is published only after checking STOP. */
static inline unsigned ext_fwd_rx_normalize(unsigned sample) {
    return (sample & 3u) | ((sample >> 4) & 12u) | ((sample >> 8) & 48u);
}
static inline unsigned ext_fwd_compress(ext_fwd_mask_t mask, unsigned sample) {
    unsigned v = ext_fwd_rx_normalize(sample);
    if (mask == 31u || mask == 63u) return v & mask;
    unsigned result = 0, k = 0;
    for (unsigned i = 0; i < 6; ++i) if (mask & (1u << i))
        result |= ((v >> i) & 1u) << k++;
    return result;
}
static inline bool ext_fwd_unpack_pair(ext_fwd_mask_t mask, uint32_t a,
        uint32_t b, uint16_t *value) {
    uint32_t v;
    if (mask == 63u) {
        v = ext_fwd_rx_normalize(a) | (ext_fwd_rx_normalize(a>>16) << 6) |
            (ext_fwd_rx_normalize(b>>16) << 12);
    } else if (mask == 31u) {
        v = (ext_fwd_rx_normalize(a)&31u) | ((ext_fwd_rx_normalize(a>>16)&31u) << 5) |
            ((ext_fwd_rx_normalize(b)&31u) << 10) | ((ext_fwd_rx_normalize(b>>16)&31u) << 15);
    } else {
        unsigned w = ext_fwd_width(mask);
        unsigned n = ext_fwd_symbols(mask);
        v = ext_fwd_compress(mask,a) | (ext_fwd_compress(mask,a>>16) << w);
        if (n == 3) v |= ext_fwd_compress(mask,b>>16) << (2u*w);
        else v |= (ext_fwd_compress(mask,b) << (2u*w)) |
                  (ext_fwd_compress(mask,b>>16) << (3u*w));
    }
    if (v > 0xffffu) return false;
    *value = (uint16_t)~v;
    return true;
}
