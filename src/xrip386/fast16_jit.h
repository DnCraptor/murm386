#ifndef FAST16_JIT_H
#define FAST16_JIT_H

/* Traces for fast16 (fast16_jit.c). f16.table points to 1 << JIT16_BITS
 * pairs { IP | CS << 16, code | 1 }, -1 for none, and JIT16_PROBES - 1 more;
 * before them there are
 * 1 << JIT16_COUNT_BITS bytes, jumps to addresses without a trace, up to 0;
 * before those JIT16_TRACES halfwords, the heat of each trace. */
#ifndef JIT16_BITS
#define JIT16_BITS 9
#endif
#define JIT16_COUNT_BITS 10
#define JIT16_PROBES 4
#ifndef JIT16_TRACES
#define JIT16_TRACES 256
#endif
#define JIT16_HEAT (2 * JIT16_TRACES + (1 << JIT16_COUNT_BITS))

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t traces, insns, bytes;      /* translated since the start */
    uint32_t live;                      /* now */
    uint32_t flushes, killed, links, attempts, cold, evicted, compactions;
} jit16_stats_t;
extern jit16_stats_t jit16_stats;

/* Records a path from here on. False: no place for it, or it is there. */
bool jit16_record_begin(uint32_t cs_base, uint32_t ip);
/* Can the instruction at ip be a part of the trace? 0 no, 1 by fast16, 2 only
 * by XRIP (translated all the same) */
unsigned jit16_record_insn(uint32_t cs_base, uint32_t ip);
/* It ran; the next one. False: the trace ends after it. */
bool jit16_record_next(uint32_t cs_base, uint32_t next_ip);
/* Translates what was recorded. stuck: the next one is not for fast16. */
bool jit16_record_end(bool stuck);

extern bool jit16_busy;                 /* fast16 runs, maybe a trace (a port handler can run guest code) */
extern bool jit16_on;                   /* it has its memory; else jit16_ready() may get it */
extern bool jit16_stale;                /* jit16_reset() is due, from outside */
extern bool jit16_lent;                 /* xlat_cache.c: its arena has PM32 code */
bool jit16_ready(void);
void jit16_reset(void);                 /* forgets all; not from within a trace */
void jit16_flush(void);                 /* the same, from anywhere */
void jit16_release(void);               /* its memory goes */
uint8_t *jit16_arena(uint32_t *size);   /* xlat_cache.c: SRAM for the traces */
void *jit16_memory(uint32_t size);      /* PSRAM */
extern const uint32_t jit16_memory_size;
void jit16_tick(void);                  /* the counters start again, now and then */
void jit16_code_written(void);          /* xlat_write_lo .. xlat_write_hi */
void *jit16_table(void);                /* cpu_state.f16.table */

#if defined(XLAT_HOST_TEST)
void jit16_dump(const char *name);      /* the traces and their code, for tools/cycle_model */
#endif

#endif
#endif
