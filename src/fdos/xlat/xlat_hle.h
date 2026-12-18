/* Flash-resident replacements for completely identified guest functions. */
#ifndef FDOS_XLAT_HLE_H
#define FDOS_XLAT_HLE_H

#include "xlat.h"

#ifndef XLAT_HLE
#define XLAT_HLE 1
#endif

/* The per-call string bodies and the helpers on their path run from the
 * spare SRAM bank (SCRATCH_Y) where the build leaves it free (pcsample.c):
 * executed from flash, they are refetched through the XIP cache that guest
 * PSRAM keeps evicting. Elsewhere they stay in flash. */
#if !defined(XLAT_HOST_TEST) && defined(NO_PAGING) && defined(VGA256) && \
    defined(M2P2_HSTX_AUDIO) && !AUDIO_TRACE  /* AUDIO_TRACE fills SRAM9 */
#define XLAT_SRAM9_FN(name) __attribute__((section(".scratch_y.xlat_" #name), noinline)) name
#else
#define XLAT_SRAM9_FN(name) __attribute__((noinline)) name
#endif

#if XLAT_HLE
#define XLAT_HLE_MAX_SIGNATURE_BYTES 162u
enum { XLAT_HLE_STACK = 5, XLAT_HLE_STRCMP, XLAT_HLE_STRLEN,
       XLAT_HLE_LDIV_NEAR, XLAT_HLE_LDIV_FAR, XLAT_HLE_LREM_FAR,
       XLAT_HLE_HUFF, XLAT_HLE_STRCPY_NEAR, XLAT_HLE_STRCPY_FAR,
       XLAT_HLE_STRCMP_FAR, XLAT_HLE_STRLEN_FAR,
       XLAT_HLE_KINDS = XLAT_HLE_STRLEN_FAR };
_Static_assert(XLAT_HLE_MAX_SIGNATURE_BYTES <= 255u, "HLE binding length fits uint8_t");

/* IDs are private to the signature catalogue. Zero means no match. */
unsigned xlat_hle_lookup(const uint8_t *p, unsigned available);
/* Exact length of an active signature, zero for a retired/invalid ID. */
unsigned xlat_hle_length(unsigned kind);
/* Validate a previously identified ID without a catalogue search. */
bool xlat_hle_matches(const uint8_t *mem, uint32_t size, uint32_t key, unsigned kind);
static inline unsigned xlat_hle_kind(const uint8_t *mem, uint32_t size, uint32_t key)
{
    const uint16_t ip = (uint16_t)key;
    const uint32_t at = ((key >> 16) << 4) + ip;
    if (!mem || ip == 0xffffu || at >= size || size - at < 2u)
        return 0;
    const unsigned first = mem[at];
    if (first != 0x32u && first != 0x55u && first != 0x84u)
        return 0;
    if (mem[at+1u] != (first == 0x32u ? 0xedu : first == 0x55u ? 0x8bu : 0xcdu))
        return 0;
    uint32_t available = size - at;
    if (available > 0x10000u - ip)
        available = 0x10000u - ip;
    if (available > XLAT_HLE_MAX_SIGNATURE_BYTES)
        available = XLAT_HLE_MAX_SIGNATURE_BYTES;
    if (available < 5u)
        return 0;
    const uint8_t *p = mem + at;
    if (first == 0x84u) {
        if (p[2] != 0x75u || p[3] != 0x09u || p[4] != 0x36u)
            return 0;
    } else if (first == 0x32u) {
        if (p[2] != 0xe3u || p[3] != 6u || p[4] != 0xd1u)
            return 0;
    } else if (p[2] != 0xecu || !((p[3] == 0x8bu && p[4] == 0xd7u) ||
                                  (p[3] == 0x57u && p[4] == 0x56u) ||
                                  (p[3] == 0x53u && p[4] == 0x57u))) {
        return 0;
    }
    return xlat_hle_lookup(p, available);
}

/* Call only at a spilled-register boundary, immediately after a live match.
 * False leaves all architectural state and the instruction budget unchanged. */
bool xlat_hle_execute(xlat_rt_t *rt, unsigned kind);
#endif
#endif
