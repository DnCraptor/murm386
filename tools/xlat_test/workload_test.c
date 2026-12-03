/* Host test of the PWB2 sampling core (src/fdos/xlat/workload.h): counters,
 * windows, IRQ traces with nesting and lost handlers, the dictionary and
 * the file frame. Writes test.bin for read_workload.py. */
#include "workload.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t tick;
static uint32_t clock_us(void) { return tick; }
static int put(void *ctx, const void *data, size_t size)
{
    return !size || fwrite(data, size, 1, (FILE *)ctx) == 1;
}

int main(void)
{
    const uint32_t traces = 2;
    wl_state_t *p = calloc(1, wl_state_size(traces));
    assert(p);
    p->traces = traces;
    p->rng = 1;
    uint8_t code[15] = {0x90, 0xc3};
    uint32_t retired = 0;
    /* Main loop in PM32 (two instructions), a REP of 100 every 1000. */
    for (uint32_t i = 0; i < 3u * WL_STRIDE; ++i) {
        const uint32_t ip = 0x100000u + (i & 1u);
        wl_note(p, ip, ip, 8, WL_PM32, retired, code + (i & 1u), 15u - (i & 1u), clock_us);
        retired += (i % 1000u == 999u) ? 101u : 1u;
        ++tick;
    }
    assert(p->n.dispatch[WL_PM32][0] == 3u * WL_STRIDE && p->windows_seen == 3);
    assert(p->n.rep_n[WL_PM32][0][wl_log2(100)] == 3u * WL_STRIDE / 1000u);
    assert(p->n.rep_sum[WL_PM32][0][wl_log2(100)] == 100u * (3u * WL_STRIDE / 1000u));
    assert(p->n.dict_used == 2);
    for (unsigned w = 0; w < 3; ++w) {
        const wl_window_t *x = &p->windows[w];
        assert(x->count == WL_STEPS && x->first % WL_STRIDE <= WL_STRIDE - WL_STEPS);
        for (unsigned j = 0; j < x->count; ++j)
            assert(x->steps[j].code == ((x->first + j) & 1u) && !x->steps[j].depth);
    }
    /* A guest IRQ: PM16 handler reflected to real mode (a real-mode IRET
     * with another frame does not close it), a nested IRQ, then IRET. */
    wl_irq(p, 8, 1, 0x9000, clock_us);
    assert(p->depth == 1 && p->recording == 1);
    for (unsigned j = 0; j < 10; ++j)
        wl_note(p, 0x20b400u + j, j, 0x70, WL_PM16 | WL_M_CSBASE, retired++, code, 15, clock_us);
    wl_cr0(p, 0x11, 0x10);
    wl_int(p, 0x08, WL_RM);
    wl_note(p, 0xfea5, 0xfea5, 0xf000, WL_RM, retired++, code, 15, clock_us);
    wl_iret(p, 0x7000, clock_us);               /* real-mode frame: no match */
    assert(p->depth == 1);
    wl_irq(p, 9, 1, 0x8000, clock_us);          /* nested */
    wl_note(p, 0x1000, 0x1000, 0, WL_RM, retired++, code, 15, clock_us);
    wl_iret(p, 0x8000, clock_us);
    assert(p->depth == 1 && p->recording == 1);
    wl_cr0(p, 0x10, 0x11);
    wl_note(p, 0x20b500u, 0x100, 0x70, WL_PM16 | WL_M_CSBASE, retired++, code, 15, clock_us);
    tick += 40;
    wl_iret(p, 0x9000, clock_us);
    assert(!p->depth && !p->recording);
    const wl_trace_t *t = &p->trace[0];
    assert(t->count == 13 && t->insns == 13 && t->vector == 8 && t->flags == WL_T_DONE);
    assert(t->steps[11].depth == 2 && t->steps[12].depth == 1);
    assert(p->n.irq_n[8] == 1 && p->n.irq_n[9] == 1 && p->n.irq_insns[8] == 13);
    assert(p->n.irq_us[8] == 40 && p->n.irq_hist[8][wl_log2(13)] == 1);
    assert(p->n.cr0_pe[1][0] == 1 && p->n.cr0_pe[1][1] == 1 && p->n.ints[8][WL_RM] == 1);
    assert(p->n.dispatch[WL_PM16][1] == 11 && p->n.dispatch[WL_RM][1] == 2);
    /* A native hook served IRQ: counted, no context. */
    wl_irq(p, 8, 0, 0, clock_us);
    assert(p->n.irq_native[8] == 1 && !p->depth);
    /* A handler that never returns is given up after WL_LOST_US. */
    wl_irq(p, 8, 1, 0x9000, clock_us);
    assert(p->recording == 2);
    for (unsigned j = 0; j < 5000; ++j) {
        wl_note(p, 0x2000, 0x2000, 0, WL_RM, retired++, code, 15, clock_us);
        tick += 100;
    }
    assert(!p->depth && !p->recording && p->n.irq_lost[8] == 1);
    assert(p->trace[1].flags == WL_T_LOST && p->trace[1].count == 4095);
    /* Reservoir: further IRQs replace slots only sometimes; all counted. */
    for (unsigned k = 0; k < 100; ++k) {
        wl_irq(p, 8, 1, 0x9000, clock_us);
        for (unsigned j = 0; j < WL_TRACE_STEPS + 3u; ++j)
            wl_note(p, 0x3000, 0x3000, 0, WL_RM, retired++, code, 15, clock_us);
        wl_iret(p, 0x9000, clock_us);
    }
    assert(p->irqs_seen == 102 && p->n.irq_n[8] == 103);
    for (unsigned i = 0; i < traces; ++i)
        assert(p->trace[i].count <= WL_TRACE_STEPS);
    unsigned truncated = 0;
    for (unsigned i = 0; i < traces; ++i)
        truncated += !!(p->trace[i].flags & WL_T_TRUNCATED);
    assert(truncated <= traces);
    /* Self-modified bytes at the same address: a new dictionary entry. */
    const unsigned used = p->n.dict_used;
    uint8_t other[15] = {0xcc};
    p->active = 1;
    p->windows[0].count = 0;
    wl_note(p, 0x3000, 0x3000, 0, WL_RM, retired++, other, 15, clock_us);
    assert(p->n.dict_used == used + 1u);
    wl_io(p, 0x40, 0);
    wl_io(p, 0x43, 1);
    wl_io(p, 0x1234, 1);
    assert(p->n.io[0x40][0] == 1 && p->n.io[0x43][1] == 1 && p->n.io_far[1] == 1);
    for (unsigned i = 0; i < WL_INPUTS + 5u; ++i)
        wl_input(p, i, WL_MOUSE, 1, -1, 0, 0);
    assert(p->inputs == WL_INPUTS && p->input_lost == 5);
    FILE *f = fopen("test.bin", "wb");
    assert(f && wl_serialize(p, 0x1234, "GEOSCAPE", put, f) && !fclose(f));
    wl_clear(p);
    assert(!p->dispatches && !p->n.dict_used && p->traces == traces && !p->trace[0].count);
    printf("PWB2 state=%zu bytes (%u traces); capture test OK\n", wl_state_size(traces),
           traces);
    free(p);
    return 0;
}
