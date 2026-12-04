/*
 * murm386 xlat: ARMv8-M Mainline (Cortex-M33) Thumb-2 instruction encoder.
 *
 * Use narrow encodings when they have exactly the same register and APSR
 * semantics. Branch/BL slots and inline helper payloads retain fixed sizes.
 * Flag-setting narrow ALU instructions are emitted outside IT blocks (the
 * translator's only IT guards a BL). Encodings follow ARMv7-M / ARMv8-M.
 */
#include "xlat_internal.h"

void arm_e16(arm_emit_t *e, uint16_t hw)
{
    if (e->pos + 2 > e->cap) {
        e->full = true;
        e->over += 2;
        return;
    }
    e->buf[e->pos] = (uint8_t)hw;
    e->buf[e->pos + 1] = (uint8_t)(hw >> 8);
    e->pos += 2;
}

void arm_e32(arm_emit_t *e, uint16_t hw1, uint16_t hw2)
{
    if (e->pos + 4 > e->cap) {
        e->full = true;
        e->over += 4;
        return;
    }
    e->buf[e->pos] = (uint8_t)hw1;
    e->buf[e->pos + 1] = (uint8_t)(hw1 >> 8);
    e->buf[e->pos + 2] = (uint8_t)hw2;
    e->buf[e->pos + 3] = (uint8_t)(hw2 >> 8);
    e->pos += 4;
}

/* ThumbExpandImm in reverse: the 12-bit field for value, or -1. */
int arm_thumb_imm(uint32_t value)
{
    uint32_t byte = value & 0xffu;
    if (value <= 0xffu)
        return (int)value;
    if (byte && value == (byte | byte << 16))
        return (int)(0x100u | byte);
    byte = (value >> 8) & 0xffu;
    if (byte && value == (byte << 8 | byte << 24))
        return (int)(0x200u | byte);
    byte = value & 0xffu;
    if (byte && value == byte * 0x01010101u)
        return (int)(0x300u | byte);
    /* 1imm7 ROR rot, rot 8..31: the top set bit (8..31) becomes bit 7 of
     * value ROL rot, so it fixes the only candidate rotation. */
    const unsigned rot = (39u - (31u - (unsigned)__builtin_clz(value))) & 31u;
    const uint32_t unrotated = value << rot | value >> (32u - rot);
    if (unrotated <= 0xffu)
        return (int)(rot << 7 | (unrotated & 0x7fu));
    return -1;
}

void arm_dp_reg(arm_emit_t *e, int op, int s, int rd, int rn, int rm, int sh, int amount)
{
    /* MOV (register), T1 and ADD (register), T2 do not set flags, even
     * when both registers are low. Never use their PC/SP special cases. */
    if (sh == SH_LSL && !amount && !s &&
        (unsigned)rd < A_SP && (unsigned)rm < A_SP) {
        if (op == DP_ORR && rn == A_PC) {
            arm_e16(e, (uint16_t)(0x4600u | (rd & 8) << 4 | rm << 3 | (rd & 7)));
            return;
        }
        if (op == DP_ADD && (rd == rn || (rd == rm && (unsigned)rn < A_SP))) {
            const int other = rd == rn ? rm : rn;
            arm_e16(e, (uint16_t)(0x4400u | (rd & 8) << 4 | other << 3 | (rd & 7)));
            return;
        }
    }
    /* CMP has a narrow high-register form as well. All of these compare
     * encodings preserve exactly the same flags as the wide instruction. */
    if (s && sh == SH_LSL && !amount && rd == A_PC &&
        (unsigned)rn < A_SP && (unsigned)rm < A_SP) {
        if (op == DP_SUB) {
            const unsigned hw = (rn | rm) < 8 ? 0x4280u | (unsigned)rm << 3 | (unsigned)rn :
                0x4500u | (unsigned)(rn & 8) << 4 | (unsigned)rm << 3 | (unsigned)(rn & 7);
            arm_e16(e, (uint16_t)hw);
            return;
        }
        if ((rn | rm) < 8 && (op == DP_AND || op == DP_ADD)) {
            arm_e16(e, (uint16_t)((op == DP_AND ? 0x4200u : 0x42c0u) | rm << 3 | rn));
            return;
        }
    }
    if (s && (unsigned)rd < 8u && (unsigned)rm < 8u) {
        if (op == DP_ORR && rn == A_PC && sh <= SH_ASR && amount >= 0 && amount <= 31) {
            arm_e16(e, (uint16_t)(sh << 11 | amount << 6 | rm << 3 | rd));
            return;
        }
        if (sh == SH_LSL && !amount && (unsigned)rn < 8u) {
            if (op == DP_ADD || op == DP_SUB) {
                arm_e16(e, (uint16_t)((op == DP_ADD ? 0x1800u : 0x1a00u) | rm << 6 | rn << 3 | rd));
                return;
            }
            if (rd == rn) {
                unsigned hw = 0;
                switch (op) {
                case DP_AND: hw = 0x4000u; break;
                case DP_EOR: hw = 0x4040u; break;
                case DP_ADC: hw = 0x4140u; break;
                case DP_SBC: hw = 0x4180u; break;
                case DP_ORR: hw = 0x4300u; break;
                case DP_BIC: hw = 0x4380u; break;
                }
                if (hw) {
                    arm_e16(e, (uint16_t)(hw | rm << 3 | rd));
                    return;
                }
            }
        }
    }
    const unsigned imm5 = (unsigned)amount & 31u; /* LSR/ASR #32 would be 0; not used */
    arm_e32(e, (uint16_t)(0xea00u | (unsigned)op << 5 | (unsigned)(s & 1) << 4 | (unsigned)rn),
            (uint16_t)((imm5 >> 2) << 12 | (unsigned)rd << 8 | (imm5 & 3u) << 6 |
                       (unsigned)sh << 4 | (unsigned)rm));
}

bool arm_dp_imm(arm_emit_t *e, int op, int s, int rd, int rn, uint32_t imm)
{
    if (s && imm <= 255u) {
        if (op == DP_SUB && rd == A_PC && (unsigned)rn < 8u) {
            arm_e16(e, (uint16_t)(0x2800u | rn << 8 | imm));
            return true;
        }
        if ((unsigned)rd < 8u) {
            if (op == DP_ORR && rn == A_PC) {
                /* MOVS imm8, just like modified-immediate MOVS: C unchanged. */
                arm_e16(e, (uint16_t)(0x2000u | rd << 8 | imm));
                return true;
            }
            if ((unsigned)rn < 8u) {
                if (op == DP_ADD || op == DP_SUB) {
                    if (rd == rn) {
                        arm_e16(e, (uint16_t)((op == DP_ADD ? 0x3000u : 0x3800u) | rd << 8 | imm));
                        return true;
                    }
                    if (imm <= 7u) {
                        arm_e16(e, (uint16_t)((op == DP_ADD ? 0x1c00u : 0x1e00u) | imm << 6 | rn << 3 | rd));
                        return true;
                    }
                }
                if (op == DP_RSB && !imm) {
                    arm_e16(e, (uint16_t)(0x4240u | rn << 3 | rd));
                    return true;
                }
            }
        }
    }
    const int imm12 = arm_thumb_imm(imm);
    if (imm12 < 0)
        return false;
    arm_e32(e, (uint16_t)(0xf000u | ((unsigned)imm12 >> 11 & 1u) << 10 | (unsigned)op << 5 |
                          (unsigned)(s & 1) << 4 | (unsigned)rn),
            (uint16_t)(((unsigned)imm12 >> 8 & 7u) << 12 | (unsigned)rd << 8 |
                       ((unsigned)imm12 & 0xffu)));
    return true;
}

static void plain_imm12(arm_emit_t *e, uint16_t base, int rd, int rn, uint32_t imm12)
{
    arm_e32(e, (uint16_t)(base | (imm12 >> 11 & 1u) << 10 | (unsigned)rn),
            (uint16_t)((imm12 >> 8 & 7u) << 12 | (unsigned)rd << 8 | (imm12 & 0xffu)));
}

/* ADDW/SUBW only encode 12 unsigned bits. Larger constants must never
 * silently wrap (IDIV's signed 16-bit quotient bias is 0x8000).
 * Prefer one modified-immediate instruction; otherwise each nonzero byte
 * of the constant is independently encodable. No scratch register or
 * change to APSR, including when rd == rn. */
static void addsub_imm(arm_emit_t *e, int rd, int rn, uint32_t imm, bool sub)
{
    if (imm <= 0xfffu) {
        plain_imm12(e, sub ? 0xf2a0u : 0xf200u, rd, rn, imm);
        return;
    }
    const int op = sub ? DP_SUB : DP_ADD;
    if (arm_dp_imm(e, op, 0, rd, rn, imm))
        return;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        const uint32_t part = imm & (0xffu << shift);
        if (!part)
            continue;
        arm_dp_imm(e, op, 0, rd, rn, part);
        rn = rd;
    }
}

void arm_addw(arm_emit_t *e, int rd, int rn, uint32_t imm)
{
    addsub_imm(e, rd, rn, imm, false);
}

void arm_subw(arm_emit_t *e, int rd, int rn, uint32_t imm)
{
    addsub_imm(e, rd, rn, imm, true);
}

static void mov16(arm_emit_t *e, uint16_t base, int rd, uint32_t imm16)
{
    arm_e32(e, (uint16_t)(base | (imm16 >> 11 & 1u) << 10 | (imm16 >> 12 & 0xfu)),
            (uint16_t)((imm16 >> 8 & 7u) << 12 | (unsigned)rd << 8 | (imm16 & 0xffu)));
}

void arm_movw(arm_emit_t *e, int rd, uint32_t imm16)
{
    mov16(e, 0xf240u, rd, imm16 & 0xffffu);
}

void arm_movt(arm_emit_t *e, int rd, uint32_t imm16)
{
    mov16(e, 0xf2c0u, rd, imm16 & 0xffffu);
}

void arm_mov32(arm_emit_t *e, int rd, uint32_t value)
{
    /* MOV.W (modified immediate, S=0) leaves the flags alone. */
    if (arm_dp_imm(e, DP_ORR, 0, rd, A_PC, value))
        return;
    arm_movw(e, rd, value & 0xffffu);
    if (value >> 16)
        arm_movt(e, rd, value >> 16);
}

void arm_mov(arm_emit_t *e, int rd, int rm)
{
    arm_dp_reg(e, DP_ORR, 0, rd, A_PC, rm, SH_LSL, 0);
}

void arm_lsl(arm_emit_t *e, int rd, int rm, int amount)
{
    arm_dp_reg(e, DP_ORR, 0, rd, A_PC, rm, SH_LSL, amount);
}

void arm_lsr(arm_emit_t *e, int rd, int rm, int amount)
{
    /* LSR #0 would encode LSR #32: a plain move (32-bit operations, s = 0) */
    arm_dp_reg(e, DP_ORR, 0, rd, A_PC, rm, amount ? SH_LSR : SH_LSL, amount);
}

void arm_lsr_reg(arm_emit_t *e, int rd, int rn, int rm)
{
    arm_e32(e, (uint16_t)(0xfa20u | (unsigned)rn), (uint16_t)(0xf000u | (unsigned)rd << 8 | (unsigned)rm));
}

void arm_shift_reg(arm_emit_t *e, int sh, int rd, int rn, int rm)
{
    arm_e32(e, (uint16_t)(0xfa00u | (unsigned)sh << 5 | (unsigned)rn),
            (uint16_t)(0xf000u | (unsigned)rd << 8 | (unsigned)rm));
}

void arm_shift_imm(arm_emit_t *e, int sh, int rd, int rm, int amount)
{
    arm_dp_reg(e, DP_ORR, 0, rd, A_PC, rm, sh, amount);
}

void arm_mul(arm_emit_t *e, int rd, int rn, int rm)
{
    arm_e32(e, (uint16_t)(0xfb00u | (unsigned)rn), (uint16_t)(0xf000u | (unsigned)rd << 8 | (unsigned)rm));
}

void arm_udiv(arm_emit_t *e, int rd, int rn, int rm)
{
    arm_e32(e, (uint16_t)(0xfbb0u | (unsigned)rn), (uint16_t)(0xf0f0u | (unsigned)rd << 8 | (unsigned)rm));
}

void arm_sdiv(arm_emit_t *e, int rd, int rn, int rm)
{
    arm_e32(e, (uint16_t)(0xfb90u | (unsigned)rn), (uint16_t)(0xf0f0u | (unsigned)rd << 8 | (unsigned)rm));
}

void arm_mls(arm_emit_t *e, int rd, int rn, int rm, int ra)
{
    arm_e32(e, (uint16_t)(0xfb00u | (unsigned)rn),
            (uint16_t)((unsigned)ra << 12 | (unsigned)rd << 8 | 0x10u | (unsigned)rm));
}

void arm_sbfx(arm_emit_t *e, int rd, int rn, int lsb, int width)
{
    if (!lsb && (width == 8 || width == 16) && (unsigned)(rd | rn) < 8u) {
        arm_e16(e, (uint16_t)((width == 8 ? 0xb240u : 0xb200u) | rn << 3 | rd));
        return;
    }
    const unsigned l = (unsigned)lsb;
    arm_e32(e, (uint16_t)(0xf340u | (unsigned)rn),
            (uint16_t)((l >> 2) << 12 | (unsigned)rd << 8 | (l & 3u) << 6 |
                       (unsigned)(width - 1)));
}

void arm_bfi(arm_emit_t *e, int rd, int rn, int lsb, int width)
{
    const unsigned l = (unsigned)lsb, msb = (unsigned)(lsb + width - 1);
    arm_e32(e, (uint16_t)(0xf360u | (unsigned)rn),
            (uint16_t)((l >> 2) << 12 | (unsigned)rd << 8 | (l & 3u) << 6 | msb));
}

void arm_ubfx(arm_emit_t *e, int rd, int rn, int lsb, int width)
{
    if (!lsb && (width == 8 || width == 16) && (unsigned)(rd | rn) < 8u) {
        arm_e16(e, (uint16_t)((width == 8 ? 0xb2c0u : 0xb280u) | rn << 3 | rd));
        return;
    }
    const unsigned l = (unsigned)lsb;
    arm_e32(e, (uint16_t)(0xf3c0u | (unsigned)rn),
            (uint16_t)((l >> 2) << 12 | (unsigned)rd << 8 | (l & 3u) << 6 |
                       (unsigned)(width - 1)));
}

void arm_uxth(arm_emit_t *e, int rd, int rm)
{
    if ((unsigned)(rd | rm) < 8u) {
        arm_e16(e, (uint16_t)(0xb280u | rm << 3 | rd));
        return;
    }
    arm_e32(e, 0xfa1fu, (uint16_t)(0xf080u | (unsigned)rd << 8 | (unsigned)rm));
}

static const uint16_t ls_imm_base[] = {
    [LS_STR] = 0xf8c0u, [LS_STRB] = 0xf880u, [LS_STRH] = 0xf8a0u,
    [LS_LDR] = 0xf8d0u, [LS_LDRB] = 0xf890u, [LS_LDRH] = 0xf8b0u,
};

static const uint16_t ls_reg_base[] = {
    [LS_STR] = 0xf840u, [LS_STRB] = 0xf800u, [LS_STRH] = 0xf820u,
    [LS_LDR] = 0xf850u, [LS_LDRB] = 0xf810u, [LS_LDRH] = 0xf830u,
};

void arm_ls_imm(arm_emit_t *e, int kind, int rt, int rn, uint32_t imm12)
{
    static const uint16_t narrow[] = {
        [LS_STR] = 0x6000u, [LS_STRB] = 0x7000u, [LS_STRH] = 0x8000u,
        [LS_LDR] = 0x6800u, [LS_LDRB] = 0x7800u, [LS_LDRH] = 0x8800u,
    };
    static const uint8_t scale[] = {2, 0, 1, 2, 0, 1};
    const unsigned shift = scale[kind];
    if ((unsigned)(rt | rn) < 8u && !(imm12 & ((1u << shift) - 1u)) && (imm12 >> shift) < 32u) {
        arm_e16(e, (uint16_t)(narrow[kind] | (imm12 >> shift) << 6 | rn << 3 | rt));
        return;
    }
    if (rn == A_SP && (unsigned)rt < 8u && (kind == LS_LDR || kind == LS_STR) &&
        imm12 <= 1020u && !(imm12 & 3u)) {
        arm_e16(e, (uint16_t)((kind == LS_LDR ? 0x9800u : 0x9000u) | rt << 8 | imm12 >> 2));
        return;
    }
    arm_e32(e, (uint16_t)(ls_imm_base[kind] | (unsigned)rn),
            (uint16_t)((unsigned)rt << 12 | (imm12 & 0xfffu)));
}

void arm_ls_reg(arm_emit_t *e, int kind, int rt, int rn, int rm)
{
    static const uint16_t narrow[] = {
        [LS_STR] = 0x5000u, [LS_STRB] = 0x5400u, [LS_STRH] = 0x5200u,
        [LS_LDR] = 0x5800u, [LS_LDRB] = 0x5c00u, [LS_LDRH] = 0x5a00u,
    };
    if ((unsigned)(rt | rn | rm) < 8u) {
        arm_e16(e, (uint16_t)(narrow[kind] | rm << 6 | rn << 3 | rt));
        return;
    }
    arm_e32(e, (uint16_t)(ls_reg_base[kind] | (unsigned)rn),
            (uint16_t)((unsigned)rt << 12 | (unsigned)rm));
}

void arm_strd(arm_emit_t *e, int rt, int rt2, int rn, uint32_t imm)
{
    arm_e32(e, (uint16_t)(0xe9c0u | (unsigned)rn),
            (uint16_t)((unsigned)rt << 12 | (unsigned)rt2 << 8 | (imm >> 2 & 0xffu)));
}

void arm_push(arm_emit_t *e, uint16_t list)
{
    if (list && !(list & 0xbf00u) && (list & (list - 1u))) {
        arm_e16(e, (uint16_t)(0xb400u | (list & 0xffu) | (list >> 6 & 0x100u)));
        return;
    }
    arm_e32(e, 0xe92du, list);   /* STMDB SP!, {list} */
}

void arm_pop(arm_emit_t *e, uint16_t list)
{
    if (list && !(list & 0x7f00u) && (list & (list - 1u))) {
        arm_e16(e, (uint16_t)(0xbc00u | (list & 0xffu) | (list >> 7 & 0x100u)));
        return;
    }
    arm_e32(e, 0xe8bdu, list);   /* LDMIA SP!, {list} */
}

void arm_bx(arm_emit_t *e, int rm)
{
    arm_e16(e, (uint16_t)(0x4700u | (unsigned)rm << 3));
}

void arm_blx(arm_emit_t *e, int rm)
{
    arm_e16(e, (uint16_t)(0x4780u | (unsigned)rm << 3));
}

uint32_t arm_branch_slot(arm_emit_t *e)
{
    const uint32_t at = e->pos;
    arm_e32(e, 0xbf00u, 0xbf00u); /* two NOPs until patched */
    return at;
}

bool arm_patch_branch(arm_emit_t *e, uint32_t at, uint32_t target, int cond)
{
    if (target == UINT32_MAX) /* no label: an interior instruction was folded */
        return false;
    const int32_t off = (int32_t)target - (int32_t)(at + 4u);
    uint16_t hw1, hw2;
    if (at + 4u > e->cap)
        return false;
    if (cond == C_AL) {
        /* B.W, T4: S:I1:I2:imm10:imm11:0 */
        if (off < -(1 << 24) || off >= (1 << 24))
            return false;
        const uint32_t u = (uint32_t)off;
        const uint32_t s = u >> 24 & 1u, i1 = u >> 23 & 1u, i2 = u >> 22 & 1u;
        const uint32_t j1 = (~i1 ^ s) & 1u, j2 = (~i2 ^ s) & 1u;
        hw1 = (uint16_t)(0xf000u | s << 10 | (u >> 12 & 0x3ffu));
        hw2 = (uint16_t)(0x9000u | j1 << 13 | j2 << 11 | (u >> 1 & 0x7ffu));
    } else {
        /* B<c>.W, T3: S:J2:J1:imm6:imm11:0 */
        if (off < -(1 << 20) || off >= (1 << 20))
            return false;
        const uint32_t u = (uint32_t)off;
        const uint32_t s = u >> 20 & 1u, j2 = u >> 19 & 1u, j1 = u >> 18 & 1u;
        hw1 = (uint16_t)(0xf000u | s << 10 | (uint32_t)cond << 6 | (u >> 12 & 0x3fu));
        hw2 = (uint16_t)(0x8000u | j1 << 13 | j2 << 11 | (u >> 1 & 0x7ffu));
    }
    e->buf[at] = (uint8_t)hw1;
    e->buf[at + 1] = (uint8_t)(hw1 >> 8);
    e->buf[at + 2] = (uint8_t)hw2;
    e->buf[at + 3] = (uint8_t)(hw2 >> 8);
#if XLAT_SRAM_ARENA_SIZE
    if (e->reloc && at >= e->origin && target < e->origin) {
        const uint32_t site = at - e->origin;
        if (site > UINT16_MAX || target > UINT16_MAX || e->n_reloc >= XLAT_RELOC_MAX)
            e->reloc_overflow = true;
        else
            e->reloc[e->n_reloc++] = (target << 16) | site;
    }
#endif
    return true;
}

/* BL target: the B.W (T4) encoding with bit 14 of the second halfword set. */
bool arm_bl(arm_emit_t *e, uint32_t target)
{
    const uint32_t at = arm_branch_slot(e);
    if (e->full || !arm_patch_branch(e, at, target, C_AL))
        return false;
    e->buf[at + 3] |= 0x40u;
    return true;
}

#if XLAT_SRAM_ARENA_SIZE
/* Identical trampoline layout in both tiers. Only recorded external
 * branches are patched; local branches and inline payloads stay intact. */
bool arm_relocate_region(uint8_t *dst, uint32_t at, const uint8_t *src,
                         uint32_t len, const uint32_t *reloc, unsigned n,
                         uint32_t trampoline_end)
{
    xlat_memcpy(dst + at, src, len);
    arm_emit_t e = {.buf = dst, .cap = at + len};
    for (unsigned i = 0; i < n; ++i) {
        const uint32_t rec = reloc[i], site = rec & 0xffffu, target = rec >> 16;
        if ((site & 1u) || site + 4u > len || (target & 1u) || target >= trampoline_end)
            return false;
        const uint32_t off = at + site;
        const uint16_t hw1 = dst[off] | (uint16_t)dst[off + 1] << 8;
        const uint16_t hw2 = dst[off + 2] | (uint16_t)dst[off + 3] << 8;
        if ((hw1 & 0xf800u) != 0xf000u || !(hw2 & 0x8000u))
            return false;
        const int cond = hw2 & 0x1000u ? C_AL : (hw1 >> 6) & 15u;
        const bool link = (hw2 & 0xd000u) == 0xd000u;
        if (!arm_patch_branch(&e, off, target, cond))
            return false;
        if (link)
            dst[off + 3] |= 0x40u;
    }
    return true;
}
#endif
