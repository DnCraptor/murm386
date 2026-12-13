#ifndef MURM386_FRANK_THUMB_IMPORT_H
#define MURM386_FRANK_THUMB_IMPORT_H

#include <stdint.h>

/* R_ARM_THM_CALL and R_ARM_THM_JUMP24 against an undefined function have
 * the canonical REL addend -4. Restrict the initial import path to these
 * encodings; do not silently truncate an out-of-range Thumb-2 branch. */
static inline int frank_thumb_import_encode(uint16_t *a, uint16_t *b,
                                            uint32_t site, uint32_t dest,
                                            int jump)
{
    if ((site & 1u) || (dest & 1u) || *a != 0xf7ffu ||
        *b != (jump ? 0xbffeu : 0xfffeu))
        return -1;
    const int64_t delta = (int64_t)dest - (int64_t)site - 4;
    if (delta < -16777216 || delta > 16777214 || (delta & 1))
        return -1;
    const uint32_t u = (uint32_t)delta;
    const uint32_t s = (u >> 24) & 1u;
    const uint32_t j1 = (~((u >> 23) ^ s)) & 1u;
    const uint32_t j2 = (~((u >> 22) ^ s)) & 1u;
    *a = (uint16_t)(0xf000u | (s << 10) | ((u >> 12) & 0x3ffu));
    *b = (uint16_t)((jump ? 0x9000u : 0xd000u) |
                    (j1 << 13) | (j2 << 11) | ((u >> 1) & 0x7ffu));
    return 0;
}

/* Literal-load veneers require word alignment; direct Thumb targets do not. */
static inline int frank_thumb_import_branch(uint16_t *a, uint16_t *b,
                                            uint32_t site, uint32_t veneer,
                                            int jump)
{
    if (veneer & 3u)
        return -1;
    return frank_thumb_import_encode(a, b, site, veneer, jump);
}

#endif
