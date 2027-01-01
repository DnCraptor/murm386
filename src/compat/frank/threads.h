/* Threads of a Frank program: fk_thread_* of frank-dev's fk.h. A function
 * runs beside the main program on a stack of its own, taken from the
 * program's heap. They take turns only where one of them waits: fk_yield(),
 * fk_sleep_ms(), sleep(), usleep() and fk_thread_yield(). So the firmware is
 * never entered twice and needs no locks; a thread that never waits keeps
 * the processor.
 *
 * A turn saves the registers a function must keep (r4-r11, sp, lr, s16-s31)
 * and MSPLIM, and loads the next thread's. The table is in the program's
 * heap, too, and goes with it: this costs one pointer of SRAM.
 * Included privately by exports.c, RP2350 only. miniJVM needs them.
 */
#ifndef MURM_FRANK_THREADS_H
#define MURM_FRANK_THREADS_H

#define FRANK_THREADS 8u            /* 0 is the main program */
#define FRANK_THREAD_MIN_STACK 4096u
#define FRANK_THREAD_GUARD 64u      /* MSPLIM above the end of the stack */

typedef struct {
    uint32_t r4_r11[8], sp, lr;
    uint32_t s16_s31[16];
    uint32_t limit;
} frank_thread_regs;
_Static_assert(offsetof(frank_thread_regs, sp) == 32 && offsetof(frank_thread_regs, s16_s31) == 40 &&
               offsetof(frank_thread_regs, limit) == 104, "frank_thread_turn()");
enum { FRANK_THREAD_FREE, FRANK_THREAD_RUNS, FRANK_THREAD_ENDED };
typedef struct {
    frank_thread_regs regs;
    void (*fn)(void *);
    void *arg;
    void *stack;
    uint8_t state;
} frank_thread;
typedef struct {
    frank_thread thread[FRANK_THREADS];
    unsigned now, others;           /* the one that runs; threads besides the main program */
} frank_thread_set;

static frank_thread_set *frank_threads;

/* A program starts or ends (stdio.c): its own threads, and those of the
 * program that started it back again. */
void *frank_threads_swap(void *next)
{
    void *const was = frank_threads;
    frank_threads = next;
    return was;
}

/* From one thread into another: returns where the other one gave way.
 * MSPLIM is off while SP moves, as either stack may be the lower one. */
static void __attribute__((naked, noinline)) frank_thread_turn(frank_thread_regs *from, const frank_thread_regs *to)
{
    __asm volatile(
        "stmia  r0!, {r4-r11}\n"
        "mov    r2, sp\n"
        "strd   r2, lr, [r0], #8\n"
        "vstmia r0!, {s16-s31}\n"
        "mrs    r2, msplim\n"
        "str    r2, [r0]\n"
        "movs   r2, #0\n"
        "msr    msplim, r2\n"
        "ldmia  r1!, {r4-r11}\n"
        "ldrd   r2, lr, [r1], #8\n"
        "mov    sp, r2\n"
        "vldmia r1!, {s16-s31}\n"
        "ldr    r2, [r1]\n"
        "msr    msplim, r2\n"
        "bx     lr\n");
}

static unsigned frank_thread_after(const frank_thread_set *set)
{
    for (unsigned k = 1; k <= FRANK_THREADS; ++k) {
        const unsigned i = (set->now + k) % FRANK_THREADS;
        if (set->thread[i].state == FRANK_THREAD_RUNS) return i;
    }
    return set->now;
}

/* The next thread's turn, if there is another one. */
static void frank_thread_next(void)
{
    frank_thread_set *const set = frank_threads;
    if (!set || !set->others) return;
    const unsigned to = frank_thread_after(set), from = set->now;
    if (to == from) return;
    set->now = to;
    frank_thread_turn(&set->thread[from].regs, &set->thread[to].regs);
}

/* The thread that runs is over: its stack stays until the slot is used
 * again or the program ends, as it is still the stack here. */
static void __attribute__((noreturn)) frank_thread_over(void)
{
    frank_thread_set *const set = frank_threads;
    const unsigned from = set->now;
    set->thread[from].state = FRANK_THREAD_ENDED;
    set->others--;
    set->now = frank_thread_after(set);     /* the main program at least */
    frank_thread_turn(&set->thread[from].regs, &set->thread[set->now].regs);
    for (;;) {}
}

/* A new thread begins here, on its own stack. */
static void __attribute__((noreturn)) frank_thread_begin(void)
{
    frank_thread *const t = &frank_threads->thread[frank_threads->now];
    t->fn(t->arg);
    frank_thread_over();
}

/* The program ends from a thread: the way out goes back to the stack of the
 * main program, which MSPLIM of this one may forbid. */
static void frank_thread_leave(void)
{
    if (frank_threads && frank_threads->now)
        __asm volatile("movs r0, #0\n msr msplim, r0" ::: "r0");
}

static int frank_thread_start(void (*fn)(void *), void *arg, unsigned stack)
{
    typedef void *(*calloc_fn)(size_t, size_t);
    typedef void (*free_fn)(void *);
    if (!fn) return -1;
    frank_thread_set *set = frank_threads;
    if (!set) {
        set = ((calloc_fn)dos_api_table_ptrs[112])(1, sizeof *set);
        if (!set) return -1;
        set->thread[0].state = FRANK_THREAD_RUNS;
        frank_threads = set;
    }
    unsigned i = 1;
    while (i < FRANK_THREADS && set->thread[i].state == FRANK_THREAD_RUNS) ++i;
    if (i == FRANK_THREADS) return -1;
    if (stack < FRANK_THREAD_MIN_STACK) stack = FRANK_THREAD_MIN_STACK;
    stack = (stack + 7u) & ~7u;
    uint8_t *const memory = ((calloc_fn)dos_api_table_ptrs[112])(1, stack + 8u);
    if (!memory) return -1;
    frank_thread *const t = &set->thread[i];
    if (t->stack) ((free_fn)dos_api_table_ptrs[114])(t->stack);
    nf_memset(t, 0, sizeof *t);
    t->fn = fn; t->arg = arg; t->stack = memory; t->state = FRANK_THREAD_RUNS;
    t->regs.sp = ((uint32_t)(uintptr_t)memory + stack) & ~7u;
    t->regs.lr = (uint32_t)(uintptr_t)frank_thread_begin;
    t->regs.limit = (uint32_t)(uintptr_t)memory + FRANK_THREAD_GUARD;
    set->others++;
    return (int)i;
}

static int frank_thread_self(void) { return frank_threads ? (int)frank_threads->now : 0; }
static int frank_thread_alive(int thread)
{
    if (!frank_threads) return thread == 0;
    return thread >= 0 && (unsigned)thread < FRANK_THREADS &&
           frank_threads->thread[thread].state == FRANK_THREAD_RUNS;
}
#endif
