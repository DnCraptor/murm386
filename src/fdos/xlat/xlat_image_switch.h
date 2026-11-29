#ifndef XLAT_IMAGE_SWITCH_H
#define XLAT_IMAGE_SWITCH_H

#include <stdbool.h>
#include <stdint.h>

/* A startup discovery hint, not a replacement for the guest indirect JMP.
 * Recognize unsigned bounds, a word index and a CS-relative near table.
 * No assumptions about DS, runtime registers or table immutability. */
typedef struct {
    uint16_t table;
    uint32_t count;
    uint32_t dispatch_end; /* exclusive offset in CS, can equal 0x10000 */
} xlat_image_switch_t;

static inline uint16_t image_switch_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

static inline bool image_switch_match(const uint8_t *p, uint32_t n,
                                      uint16_t ip, xlat_image_switch_t *out)
{
    uint32_t k = 0, bound;
    unsigned reg;
    if (n < 3u || n > 0x10000u - ip)
        return false;
    /* CMP AX,imm16 or CMP r16,imm16/sign-extended imm8. */
    if (p[0] == 0x3du) {
        reg = 0; bound = image_switch_u16(p + 1); k = 3;
    } else if ((p[0] == 0x81u || p[0] == 0x83u) && (p[1] & 0xf8u) == 0xf8u) {
        reg = p[1] & 7u;
        if (p[0] == 0x81u) {
            if (n < 4u) return false;
            bound = image_switch_u16(p + 2); k = 4;
        } else {
            if (p[2] & 0x80u) return false;
            bound = p[2]; k = 3;
        }
    } else return false;
    if (bound >= 0x8000u) return false; /* doubling must not wrap */

    /* JA default, or JBE over a short/near JMP default. */
    unsigned cc;
    int32_t rel;
    if (n - k >= 2u && (p[k] == 0x77u || p[k] == 0x76u)) {
        cc = p[k] & 1u;
        rel = (int8_t)p[k + 1]; k += 2;
    } else if (n - k >= 4u && p[k] == 0x0fu && (p[k+1] == 0x87u || p[k+1] == 0x86u)) {
        cc = p[k+1] & 1u;
        rel = (int16_t)image_switch_u16(p + k + 2); k += 4;
    } else return false;
    uint16_t outside = (uint16_t)(ip + k + rel);
    if (!cc) {
        const uint32_t skip = (uint32_t)ip + k + rel;
        if (n - k >= 2u && p[k] == 0xebu) {
            rel = (int8_t)p[k+1]; k += 2;
        } else if (n - k >= 3u && p[k] == 0xe9u) {
            rel = (int16_t)image_switch_u16(p + k + 1); k += 3;
        } else return false;
        if (skip != (uint32_t)ip + k) return false;
        outside = (uint16_t)(ip + k + rel);
    }

    /* Exactly one doubling and optionally one register transfer, in either
     * order. ADD r,r / SHL r,1 and MOV/XCHG register forms only. */
    bool scaled = false, moved = false;
    for (unsigned i = 0; i < 2u && k < n; ++i) {
        unsigned op = p[k], a, b;
        if (!scaled && n - k >= 2u &&
            (((op == 0x01u || op == 0x03u) && p[k+1] == (0xc0u | reg << 3 | reg)) ||
             (op == 0xd1u && p[k+1] == (0xe0u | reg)))) {
            scaled = true; k += 2; continue;
        }
        if (!scaled && n - k >= 3u && op == 0xc1u && p[k+1] == (0xe0u | reg) && p[k+2] == 1u) {
            scaled = true; k += 3; continue;
        }
        if (moved) break;
        if (op >= 0x91u && op <= 0x97u) {
            a = 0; b = op & 7u;
            if (reg != a && reg != b) break;
            reg = reg == a ? b : a; k++; moved = true; continue;
        }
        if (n - k < 2u || (p[k+1] & 0xc0u) != 0xc0u) break;
        a = (p[k+1] >> 3) & 7u; b = p[k+1] & 7u;
        if (op == 0x87u && (reg == a || reg == b)) reg = reg == a ? b : a;
        else if (op == 0x89u && reg == a) reg = b;
        else if (op == 0x8bu && reg == b) reg = a;
        else break;
        k += 2; moved = true;
    }
    if (!scaled || n - k < 3u || p[k] != 0x2eu || p[k+1] != 0xffu)
        return false;
    const unsigned m = p[k+2], mod = m >> 6, rm = m & 7u;
    if ((m & 0x38u) != 0x20u || mod == 3u ||
        !((reg == 3u && rm == 7u) || (reg == 6u && rm == 4u) ||
          (reg == 7u && rm == 5u) || (reg == 5u && rm == 6u && mod)))
        return false;
    k += 3;
    uint16_t table = 0;
    if (mod == 1u) {
        if (n - k < 1u) return false;
        table = (uint16_t)(int16_t)(int8_t)p[k++];
    } else if (mod == 2u) {
        if (n - k < 2u) return false;
        table = image_switch_u16(p + k); k += 2;
    }
    if ((uint32_t)outside >= ip && (uint32_t)outside < (uint32_t)ip + k)
        return false;
    const uint32_t end = (uint32_t)table + 2u * (bound + 1u);
    if (end > 0x10000u || ((uint32_t)table < (uint32_t)ip + k && end > ip))
        return false;
    *out = (xlat_image_switch_t){table, bound + 1u, (uint32_t)ip + k};
    return true;
}

#endif
