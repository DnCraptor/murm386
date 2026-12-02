/* Streaming execution trace. See stream_trace.h. */
#include "stream_trace.h"

#if XLAT_STREAM_TRACE
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "ff.h"
#include "../../board_config.h"
#include "../psram_alloc.h"
#include "../psram_layout.h"
#include "hardware/structs/xip.h"

extern uint32_t get_uticks(void);

#if defined(VGA256) && defined(M2P2_HSTX_AUDIO)
#define ST_DATA __attribute__((section(".scratch_y.st_ctl")))
#else
#define ST_DATA
#endif

#define ST_OWNER 0xfffdu            /* not a DOS segment: 0xffff JIT, 0xfffe audio */
#define ST_RING_BYTES (256u * 1024u)
#define ST_REC_BYTES 32u
#define ST_RING (ST_RING_BYTES / ST_REC_BYTES)
#define ST_MERGE 8u                 /* records kept back for merging */
#define ST_FLUSH_BYTES (128u * 1024u)
#define ST_FLUSH_US 1000000u
#define ST_IRQ_NEST 8u
#define ST_IRQ_LOST_US 50000u
#define ST_SVC_SMALL_US 200u        /* shorter device services are only summed */
#define ST_VERSION 2u

typedef struct {
    uint8_t type, sub, nest, mode;
    uint32_t t, count;
    uint32_t a, b, c, d, e;
} st_rec_t;
_Static_assert(sizeof(st_rec_t) == ST_REC_BYTES, "32-byte records");

typedef struct {
    stream_trace_pm32_t pm32;       /* first: stream_trace_pm32 points here */
    uint32_t head, tail;            /* record numbers; ring index = n % ST_RING */
    uint32_t dropped, dropped_noted, suppressed, svc_small_us;
    uint32_t last_flush;
    uint8_t native, irq_depth, open, failed;
    uint8_t file_no, delivery, pad[2];
    /* Running totals of the saturating XIP cache counters (cleared on
     * every read) and of the native helper calls. */
    uint32_t xip_acc, xip_hit, refill_us, cnt[ST_CNTS];
    /* Per native depth: time of handlers that returned to that depth and
     * of IRQs that closed there; XRIP chunks at that depth exclude it. */
    uint32_t excl[16], native_t0s[16];
    uint32_t irq_cr0, irq_ints, irq_acc0, irq_hit0;
    uint32_t irq_frame[ST_IRQ_NEST], irq_entry[ST_IRQ_NEST];
    uint32_t irq_t0[ST_IRQ_NEST], irq_r0[ST_IRQ_NEST];
    uint8_t irq_vec[ST_IRQ_NEST];
    FIL file;
    st_rec_t ring[ST_RING];
} st_ctl_t;

stream_trace_pm32_t *stream_trace_pm32 ST_DATA;
#define CTL ((st_ctl_t *)stream_trace_pm32)

enum { M_NONE, M_EQUAL, M_SUM_CD, M_SUM_CDE };
static const uint8_t merge_mode[ST_TYPES] = {
    [ST_BURST] = M_SUM_CDE, [ST_XRIP] = M_SUM_CD, [ST_PM32] = M_SUM_CD,
    [ST_PM32_SKIP] = M_SUM_CD, [ST_RM16] = M_SUM_CD, [ST_INT] = M_EQUAL,
    [ST_NATIVE] = M_SUM_CD, [ST_ESC] = M_SUM_CD, [ST_IRQ] = M_SUM_CDE,
    [ST_CR0] = M_EQUAL, [ST_SVC] = M_SUM_CDE,
    [ST_PM32X] = M_SUM_CDE, [ST_PM32H] = M_SUM_CDE, [ST_PM32F] = M_SUM_CDE,
    [ST_IRQX] = M_SUM_CDE,
};
/* Guest execution records: not recorded inside a hardware IRQ handler. */
static const uint8_t exec_class[ST_TYPES] = {
    [ST_BURST] = 1, [ST_XRIP] = 1, [ST_PM32] = 1, [ST_PM32_SKIP] = 1,
    [ST_RM16] = 1, [ST_INT] = 1, [ST_NATIVE] = 1, [ST_ESC] = 1, [ST_CR0] = 1,
    [ST_PM32X] = 1, [ST_PM32H] = 1, [ST_PM32F] = 1,
};

uint32_t stream_trace_now(void) { return get_uticks(); }

void stream_trace_reset(void)
{
    st_ctl_t *old = CTL;
    if (old && old->open) {
        /* The pool bookkeeping was reset, the bytes are still there. */
        f_close(&old->file);
        old->open = 0;
    }
    const uint8_t file_no = old ? old->file_no : 0xffu;
    stream_trace_pm32 = NULL;
    fdos_psram_span *span = fdos_native_span_reserve(ST_OWNER,
        (uint32_t)((sizeof(st_ctl_t) + 1023u) & ~1023u));
    if (!span) {
        printf("[TRACE] no PSRAM span (%u bytes): trace off\n", (unsigned)sizeof(st_ctl_t));
        return;
    }
    st_ctl_t *c = (st_ctl_t *)((uintptr_t)PSRAM_BASE_ADDR + FDOS_XMS_EMB_BASE_PHYS + span->base);
    memset(c, 0, offsetof(st_ctl_t, ring));
    c->file_no = file_no;
    c->last_flush = get_uticks();
    stream_trace_pm32 = &c->pm32;
    printf("[TRACE] ring %u records in PSRAM\n", (unsigned)ST_RING);
}

static st_rec_t *slot(st_ctl_t *c, uint32_t n) { return &c->ring[n % ST_RING]; }

/* The hardware counters saturate: fold them into the totals and clear.
 * They count every cached XIP access (flash and PSRAM, both cores). */
static void xip_poll(st_ctl_t *c)
{
    const uint32_t acc = xip_ctrl_hw->ctr_acc, hit = xip_ctrl_hw->ctr_hit;
    xip_ctrl_hw->ctr_acc = 0;
    xip_ctrl_hw->ctr_hit = 0;
    c->xip_acc += acc;
    c->xip_hit += hit;
}

static void put(st_ctl_t *c, unsigned type, unsigned sub, unsigned mode, uint32_t now,
                uint32_t a, uint32_t b, uint32_t cc, uint32_t d, uint32_t e)
{
    const unsigned nest = (c->native > 15u ? 15u : c->native) | (c->irq_depth ? 0x80u : 0u);
    const unsigned m = type < ST_TYPES ? merge_mode[type] : M_NONE;
    if (m != M_NONE) {
        const uint32_t back = c->head - c->tail < ST_MERGE ? c->head - c->tail : ST_MERGE;
        for (uint32_t i = 1; i <= back; ++i) {
            st_rec_t *r = slot(c, c->head - i);
            if (r->type != type || r->sub != sub || r->mode != mode || r->nest != nest ||
                r->a != a || r->b != b || r->count == UINT32_MAX)
                continue;
            if (m == M_EQUAL && (r->c != cc || r->d != d || r->e != e))
                continue;
            if (m != M_EQUAL) {
                r->c += cc;
                r->d += d;
                r->e = m == M_SUM_CDE ? r->e + e : e;
            }
            ++r->count;
            r->t = now;
            return;
        }
    }
    if (c->head - c->tail >= ST_RING) {
        ++c->dropped;
        return;
    }
    if (c->dropped != c->dropped_noted && c->head - c->tail + 1u < ST_RING) {
        st_rec_t *r = slot(c, c->head++);
        *r = (st_rec_t){ST_DROP, 0, (uint8_t)nest, (uint8_t)mode, now, 1,
                        c->dropped - c->dropped_noted, 0, 0, 0, 0};
        c->dropped_noted = c->dropped;
    }
    st_rec_t *r = slot(c, c->head++);
    *r = (st_rec_t){(uint8_t)type, (uint8_t)sub, (uint8_t)nest, (uint8_t)mode, now, 1,
                    a, b, cc, d, e};
}

static void irq_close(st_ctl_t *c, uint32_t now, uint32_t retired, bool lost)
{
    /* Nested IRQs are part of the outermost one. */
    c->irq_depth = 0;
    c->excl[c->native & 15u] += now - c->irq_t0[0];
    xip_poll(c);
    put(c, ST_IRQ, c->irq_vec[0], 0, now, c->irq_entry[0], 0, now - c->irq_t0[0],
        retired - c->irq_r0[0], c->suppressed | (lost ? 0x80000000u : 0u));
    put(c, ST_IRQX, 0, 0, now, c->irq_entry[0], c->irq_cr0, c->xip_acc - c->irq_acc0,
        (c->xip_acc - c->irq_acc0) - (c->xip_hit - c->irq_hit0), c->irq_ints);
    c->suppressed = 0;
    c->irq_cr0 = c->irq_ints = 0;
}

void stream_trace_rec(unsigned type, unsigned sub, unsigned mode,
                      uint32_t a, uint32_t b, uint32_t cc, uint32_t d, uint32_t e)
{
    st_ctl_t *const c = CTL;
    if (!c)
        return;
    if (type == ST_INT && c->delivery)
        return;
    if (type == ST_SVC) {
        if (!sub && cc < ST_SVC_SMALL_US) {
            c->svc_small_us += cc;
            return;
        }
        e = c->svc_small_us;
        c->svc_small_us = 0;
    }
    const uint32_t now = get_uticks();
    if (c->irq_depth && type < ST_TYPES && exec_class[type]) {
        if (now - c->irq_t0[0] < ST_IRQ_LOST_US) {
            ++c->suppressed;
            c->irq_cr0 += type == ST_CR0;
            c->irq_ints += type == ST_INT;
            return;
        }
        /* The handler never returned through its frame (task switch,
         * stack switch, a native IRET): stop suppressing. */
        irq_close(c, now, c->irq_r0[0], true);
    }
    put(c, type, sub, mode, now, a, b, cc, d, e);
}

void stream_trace_irq_delivery(bool on)
{
    st_ctl_t *const c = CTL;
    if (c)
        c->delivery = on;
}

void stream_trace_irq_enter(unsigned vector, uint32_t frame, uint32_t entry, uint32_t retired)
{
    st_ctl_t *const c = CTL;
    if (!c)
        return;
    const unsigned k = c->irq_depth;
    if (!k) {
        xip_poll(c);
        c->irq_acc0 = c->xip_acc;
        c->irq_hit0 = c->xip_hit;
    }
    if (k < ST_IRQ_NEST) {
        c->irq_frame[k] = frame;
        c->irq_entry[k] = entry;
        c->irq_t0[k] = get_uticks();
        c->irq_r0[k] = retired;
        c->irq_vec[k] = (uint8_t)vector;
    }
    if (k < 255u)
        c->irq_depth = (uint8_t)(k + 1u);
}

void stream_trace_iret(uint32_t frame, uint32_t retired)
{
    st_ctl_t *const c = CTL;
    if (!c || !c->irq_depth)
        return;
    const unsigned k = c->irq_depth - 1u;
    if (k < ST_IRQ_NEST && c->irq_frame[k] != frame)
        return;
    if (k)
        c->irq_depth = (uint8_t)k;
    else
        irq_close(c, get_uticks(), retired, false);
}

/* A DOS program itself runs inside the native EXEC handler of its parent:
 * exclusion is per depth, not only at depth 0. */
void stream_trace_native_enter(void)
{
    st_ctl_t *const c = CTL;
    if (!c)
        return;
    if (c->native < 15u)
        c->native_t0s[c->native] = get_uticks();
    if (c->native < 255u)
        ++c->native;
}

void stream_trace_native_leave(void)
{
    st_ctl_t *const c = CTL;
    if (!c || !c->native)
        return;
    --c->native;
    /* Inside an IRQ handler it is part of the IRQ time. */
    if (c->native < 15u && !c->irq_depth)
        c->excl[c->native] += get_uticks() - c->native_t0s[c->native];
}

uint32_t stream_trace_excl_us(void)
{
    st_ctl_t *const c = CTL;
    return c ? c->excl[c->native & 15u] : 0u;
}

void stream_trace_count(unsigned which)
{
    st_ctl_t *const c = CTL;
    if (c && which < ST_CNTS)
        ++c->cnt[which];
}

void stream_trace_refill_us(uint32_t us)
{
    st_ctl_t *const c = CTL;
    if (c)
        c->refill_us += us;
}

void stream_trace_snap(stream_trace_snap_t *s)
{
    st_ctl_t *const c = CTL;
    if (!c) {
        memset(s, 0, sizeof(*s));
        return;
    }
    xip_poll(c);
    s->acc = c->xip_acc;
    s->hit = c->xip_hit;
    s->refill_us = c->refill_us;
    memcpy(s->cnt, c->cnt, sizeof(s->cnt));
}

void stream_trace_pm32_run(const stream_trace_snap_t *b, uint32_t entry, uint32_t exit)
{
    st_ctl_t *const c = CTL;
    if (!c)
        return;
    stream_trace_snap_t n;
    stream_trace_snap(&n);
    const uint32_t acc = n.acc - b->acc, miss = acc - (n.hit - b->hit);
    ST_REC(ST_PM32X, 0, 3u, entry, exit, acc, miss, n.refill_us - b->refill_us);
    uint32_t d[ST_CNTS];
    for (unsigned i = 0; i < ST_CNTS; ++i)
        d[i] = n.cnt[i] - b->cnt[i];
    if (d[ST_CNT_REFILL] | d[ST_CNT_VGA])
        ST_REC(ST_PM32H, 0, 3u, entry, exit, d[ST_CNT_REFILL], d[ST_CNT_VGA], 0);
    if (d[ST_CNT_IO] | d[ST_CNT_FPU] | d[ST_CNT_SYS])
        ST_REC(ST_PM32F, 0, 3u, entry, exit, d[ST_CNT_IO], d[ST_CNT_FPU], d[ST_CNT_SYS]);
}

void stream_trace_exec(bool start, uint16_t psp, const char *name)
{
    uint32_t w[4] = {0, 0, 0, 0};
    if (name) {
        const char *base = name;
        for (const char *p = name; *p; ++p)
            if (*p == '\\' || *p == '/' || *p == ':')
                base = p + 1;
        strncpy((char *)w, base, sizeof(w));
    }
    ST_REC(ST_EXEC, start ? 0u : 1u, 0u, w[0], w[1], w[2], w[3], psp);
}

static bool st_open(st_ctl_t *c)
{
    if (c->open)
        return true;
    if (c->failed)
        return false;
    char path[32];
    for (unsigned n = (uint8_t)(c->file_no + 1u); n < 100u; ++n) {
        snprintf(path, sizeof(path), SD_DATA_DIR_SLASH "TRACE%02u.BIN", n);
        const FRESULT r = f_open(&c->file, path, FA_WRITE | FA_CREATE_NEW);
        if (r == FR_EXIST)
            continue;
        if (r != FR_OK)
            break;
        c->open = 1;
        c->file_no = (uint8_t)n;
        const st_rec_t h = {ST_HEADER, ST_VERSION, 0, 0, get_uticks(), ST_RING,
                            0x4352544du /* "MTRC" */, ST_REC_BYTES, ST_MERGE,
                            ST_IRQ_LOST_US, 0};
        UINT bw = 0;
        if (f_write(&c->file, &h, sizeof(h), &bw) != FR_OK || bw != sizeof(h))
            break;
        printf("[TRACE] %s\n", path);
        return true;
    }
    if (c->open)
        f_close(&c->file);
    c->open = 0;
    c->failed = 1;
    printf("[TRACE] cannot create " SD_DATA_DIR_SLASH "TRACEnn.BIN: trace off\n");
    return false;
}

static bool st_write(st_ctl_t *c, uint32_t from, uint32_t n)
{
    while (n) {
        const uint32_t i = from % ST_RING;
        const uint32_t run = n < ST_RING - i ? n : ST_RING - i;
        UINT bw = 0;
        const UINT bytes = (UINT)(run * ST_REC_BYTES);
        if (f_write(&c->file, &c->ring[i], bytes, &bw) != FR_OK || bw != bytes)
            return false;
        from += run;
        n -= run;
    }
    return true;
}

void stream_trace_poll(bool force)
{
    st_ctl_t *const c = CTL;
    if (!c || c->failed)
        return;
    const uint32_t now = get_uticks();
    /* The newest records stay in the ring: they may still merge. */
    const uint32_t keep = force ? 0u : ST_MERGE;
    const uint32_t ready = c->head - c->tail > keep ? c->head - c->tail - keep : 0;
    if (!ready || (!force && ready * ST_REC_BYTES < ST_FLUSH_BYTES &&
                   now - c->last_flush < ST_FLUSH_US))
        return;
    if (!st_open(c))
        return;
    const uint32_t t0 = get_uticks();
    const bool ok = st_write(c, c->tail, ready);
    const uint32_t t1 = get_uticks();
    const bool synced = ok && f_sync(&c->file) == FR_OK;
    const uint32_t t2 = get_uticks();
    if (!synced) {
        f_close(&c->file);
        c->open = 0;
        c->failed = 1;
        printf("[TRACE] SD write failed: trace off\n");
        return;
    }
    c->tail += ready;
    c->last_flush = t2;
    /* The stall is guest time too: make it visible in the timeline. */
    put(c, ST_FLUSH, 0, 0, t2, ready * ST_REC_BYTES, c->head - c->tail, t1 - t0, t2 - t1,
        c->dropped);
}
#endif
