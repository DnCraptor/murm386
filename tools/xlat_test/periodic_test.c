/* Test the exact comparisons used by the raw hardware alarm dispatcher
 * against a 64-bit independent timeline, including wrap and catch-up. */
#include "core0_periodic.h"
#include <assert.h>
#include <stdio.h>

static uint32_t rng = 1;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng; }

int main(void)
{
    uint64_t now = UINT64_C(0xffffffff) - 100u;
    uint64_t tsr = now + 22, audio = now + 22;
    uint32_t t = (uint32_t)tsr, a = (uint32_t)audio;
    unsigned phase = 0, ticks_t = 0, ticks_a = 0;
    assert(!periodic_audio_first(t, a, true)); /* deterministic ties */
    assert(!periodic_audio_first(t, a - 1u, false));
    for (unsigned i = 0; i < 200000; ++i) {
        now += rnd() % 90u;  /* latency, multiple expired deadlines */
        for (;;) {
            const bool pick_audio = periodic_audio_first(t, a, true);
            assert(pick_audio == (audio < tsr));
            const uint32_t next = pick_audio ? a : t;
            const uint64_t expected = pick_audio ? audio : tsr;
            const bool due = periodic_due((uint32_t)now, next);
            assert(due == (expected <= now));
            if (!due) break;
            if (pick_audio) {
                unsigned delay = 22;
                phase += 1000000u % 44100u;
                if (phase >= 44100u) { phase -= 44100u; ++delay; }
                audio += delay;
                a += 0u - (uint32_t)-(int64_t)delay;
                ++ticks_a;
            } else {
                tsr += 22u;
                t += 22u;
                ++ticks_t;
            }
            assert(t == (uint32_t)tsr && a == (uint32_t)audio);
        }
    }
    /* 32-bit wrap and missed-compare cases: due immediately before/after
     * writing a deadline, exactly at the deadline, and on a stale IRQ. */
    assert(periodic_due(0, UINT32_MAX));
    assert(periodic_due(10, 10));
    assert(!periodic_due(UINT32_MAX, 0));
    assert(!periodic_due(10, 11));
    for (unsigned i = 0; i < 100000; ++i) {
        const uint64_t deadline = (uint64_t)rnd() + UINT64_C(0x100000000);
        const int d = (int)(rnd() % 201u) - 100;
        const uint64_t at = deadline + d;
        assert(periodic_due((uint32_t)at, (uint32_t)deadline) == (d >= 0));
    }
    printf("periodic: %u TSR0, %u audio deadlines; wrap/latency OK\n", ticks_t, ticks_a);
    return 0;
}
