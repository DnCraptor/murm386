/* The tick of core 0 that sleeps for i8254_idle_us() (src/main.c) against one
 * that comes every microsecond: the same IRQ 0, and at the same moments. The
 * control words, the counts and the pauses are random; the clock wraps. */
#include "i8254.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#define MOST 1000u
static uint32_t now;
uint32_t get_uticks(void) { return now; }

static uint32_t seed = 1;
static uint32_t rnd(uint32_t n) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed % n; }

static void raise_irq(void *pic, int irq, int level)
{
    assert(irq == 0);
    *(uint32_t *)pic += (uint32_t)level;
}

int main(int argc, char **argv)
{
    uint32_t every = 0, slept = 0, ticks = 0;
    PITState *const a = i8254_init(0, &every, raise_irq), *const b = i8254_init(0, &slept, raise_irq);
    const uint32_t turns = argc > 1 ? (uint32_t)atoi(argv[1]) : 6000u;
    uint64_t passed = 0;
    now = UINT32_MAX - 3000000u;
    for (uint32_t turn = 0; turn < turns; ++turn) {
        /* What the guest writes, both at the same moment, and core0_tick_soon() */
        const uint8_t control = (uint8_t)(rnd(6) << 1 | 0x30);
        const uint32_t count = rnd(3) ? 1u + rnd(3000) : rnd(65536);
        const bool stopped = !rnd(20);                  /* no count follows, for some time */
        if (rnd(4)) {
            i8254_ioport_write(a, 3, control);
            i8254_ioport_write(b, 3, control);
        }
        if (!stopped) for (unsigned k = 0; k < 2u; ++k) {
            i8254_ioport_write(a, 0, count >> 8 * k & 255u);
            i8254_ioport_write(b, 0, count >> 8 * k & 255u);
        }
        uint32_t next = now;
        for (uint32_t left = 1u + rnd(rnd(8) ? 5000 : 60000); left; --left, ++now, ++passed) {
            i8254_update_irq(a);
            if (now == next) {
                i8254_update_irq(b);
                const uint32_t idle = i8254_idle_us(b, MOST);
                assert(idle <= MOST);
                next = now + (idle ? idle : 1u);
                ++ticks;
            }
            if (every != slept) {
                fprintf(stderr, "turn %u, control %02x, count %u: %u IRQs, %u with pauses\n",
                        turn, control, count, every, slept);
                return 1;
            }
        }
    }
    assert(every > turns / 2u && ticks < passed / 100u);
    printf("PIT pauses: %u IRQs at the same microseconds, %u ticks in %llu us\n", every, ticks, (unsigned long long)passed);
    return 0;
}
