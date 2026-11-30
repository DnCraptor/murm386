/* Lazy flags shared by RM16 and PM32. */
/* x86 condition cc (Jcc low nibble) on the lazy flags in rt, as XRIP's
 * condition(). Called from generated code. */
void XLAT_HOT_FN(xlat_rt_pending)(xlat_rt_t *rt)
{
    const uint32_t op = rt->lazy_op;
    if (!(op & XLAT_LAZY_PENDING))
        return;
    const uint32_t kind = (op >> 5) & 3u, shift = op & 30u;
    const uint32_t d = rt->lazy_dst, s = rt->lazy_src;
    const bool keep = (op & XLAT_LAZY_KEEP_CF) != 0;
    if (kind == FK_ADD) {
        rt->lazy_result = d + s;
        if (!keep)
            rt->lazy_cf = rt->lazy_result < d;
    } else if (kind == FK_SUB) {
        rt->lazy_result = d - s;
        if (!keep)
            rt->lazy_cf = d < s;
        rt->lazy_src = ~s & ~((1u << shift) - 1u);   /* XRIP keeps (~src) << shift */
    } else {
        rt->lazy_result = d;
        rt->lazy_cf = 0;
    }
    rt->lazy_op = (uint8_t)(op & 0x7eu);
}

uint32_t XLAT_HOT_FN(xlat_rt_cond)(xlat_rt_t *rt, uint32_t cc)
{
    bool cf, zf, sf, of, pf;
    xlat_rt_pending(rt);
    if (rt->lazy_op) {
        const uint32_t r = rt->lazy_result, d = rt->lazy_dst, s = rt->lazy_src;
        uint32_t p = (r >> (rt->lazy_op & 31u)) & 0xffu;
        p ^= p >> 4;
        p ^= p >> 2;
        p ^= p >> 1;
        cf = rt->lazy_cf;
        zf = r == 0;
        sf = r >> 31;
        of = ((r ^ d) & (r ^ s)) >> 31;
        pf = !(p & 1u);
    } else {
        const uint32_t f = rt->eflags;
        cf = f & 1u;
        pf = f >> 2 & 1u;
        zf = f >> 6 & 1u;
        sf = f >> 7 & 1u;
        of = f >> 11 & 1u;
    }
    bool result;
    switch ((cc & 0x0fu) >> 1) {
    case 0: result = of; break;
    case 1: result = cf; break;
    case 2: result = zf; break;
    case 3: result = cf || zf; break;
    case 4: result = sf; break;
    case 5: result = pf; break;
    case 6: result = sf != of; break;
    default: result = zf || sf != of; break;
    }
    return result != (cc & 1u);
}

/* x86 flags image from the lazy state, as XRIP's resolve_flags(). */
static void resolve_rt(xlat_rt_t *rt)
{
    if (!rt->lazy_op)
        return;
    const uint32_t shift = rt->lazy_op & 31u, kind = rt->lazy_op >> 5;
    const uint32_t r = rt->lazy_result, d = rt->lazy_dst, s = rt->lazy_src;
    uint32_t p = (r >> shift) & 0xffu;
    p ^= p >> 4;
    p ^= p >> 2;
    p ^= p >> 1;
    uint32_t v = (uint32_t)rt->lazy_cf | (~p & 1u) << 2 | (uint32_t)(r == 0) << 6 |
                 (r >> 31) << 7 | (((r ^ d) & (r ^ s)) >> 31) << 11;
    uint32_t carries = d ^ s ^ r;
    if (kind == FK_SUB)
        carries = ~carries;
    if (kind != FK_LOGIC)
        v |= (carries >> shift) & 0x10u;
    rt->eflags = (rt->eflags & ~0x8d5u) | v;
    rt->lazy_op = 0;
}

uint32_t XLAT_HOT_FN(xlat_rt_resolve)(xlat_rt_t *rt)
{
    xlat_rt_pending(rt);
    resolve_rt(rt);
    return rt->eflags;
}
