/* Streaming execution trace (XLAT_STREAM_TRACE, requires XLAT_LOG,
 * XLAT_PM32 and NO_PAGING).
 *
 * Every dispatch decision of the CPU core is appended as a fixed 32-byte
 * record to a ring in a native PSRAM span and streamed to the SD card
 * (SD_DATA_DIR/TRACEnn.BIN) while the program runs, at the safe point of
 * the DOS EXEC loop (no guest code, no FatFs call in progress). Records:
 * CPU bursts, XRIP chunks, native PM32/RM16 region runs with their exit,
 * admission refusals with the reason, compilations with the reject reason,
 * evictions, compaction, cache invalidations, software INTs, native INT
 * handlers, mode switches, device service, keyboard/mouse input and the
 * trace's own SD writes (their stall is part of the timeline).
 *
 * Guest code run inside a hardware IRQ handler is not recorded record by
 * record: an IRQ is followed from its delivery to the IRET that pops its
 * frame and summarized as one IRQ record (time, instructions, suppressed
 * records). Compile/evict events inside it are still recorded.
 *
 * Repeated records (same key) within the last 8 records merge into
 * one with a count and summed durations: t is the time of the LAST merged
 * occurrence. Format and the decoder: tools/stream_trace/st_decode.py.
 *
 * Main SRAM: one pointer (SCRATCH_Y on VGA256 HSTX builds). The state, the
 * ring and the FatFs file object are in the PSRAM span. */
#ifndef FDOS_STREAM_TRACE_H
#define FDOS_STREAM_TRACE_H

#include <stdbool.h>
#include <stdint.h>

#ifndef XLAT_STREAM_TRACE
#define XLAT_STREAM_TRACE 0
#endif

#if XLAT_STREAM_TRACE

/* Record types. Field use per type: see st_decode.py (TYPES). */
enum {
    ST_HEADER = 0,
    ST_BURST,        /* sub=flags mode; a=start linear EIP b=CS c=insns d=us e=compile us */
    ST_XRIP,         /* sub=flags; a=start linear b=CS c=insns d=us without native
                        and IRQ handlers (own records) e=end linear */
    ST_PM32,         /* sub=exit|side<<4|newpass<<6; a=entry EIP b=exit EIP c=insns d=us e=side addr */
    ST_PM32_SKIP,    /* sub=why; a=EIP b=detail */
    ST_RM16,         /* sub=exit; a=entry CS:IP b=exit CS:IP c=insns d=us */
    ST_PM32_COMPILE, /* sub=reject (0 ok); a=EIP b=ARM bytes c=us d=x86 bytes
                        e=victims|compact<<8|space<<12|live regions<<16 */
    ST_PM32_EVICT,   /* a=x86 lo b=x86 len c=pass d=previous pass e=arena bytes */
    ST_PM32_EVENT,   /* sub=event; a,b detail */
    ST_RM16_COMPILE, /* sub=reject (0 ok, 0xfe deferred); a=CS:IP b=region c=us d=kind */
    ST_RM16_EVICT,   /* a=CS:IP b=linear lo c=span */
    ST_INT,          /* sub=vector; a=return linear b=EAX c=EBX d=ECX e=EDX */
    ST_NATIVE,       /* sub=vector; a=return linear b=EAX in c=us d=not handled e=EAX out */
    ST_ESC,          /* sub=BIOS stub id; a=linear b=EAX in c=us */
    ST_IRQ,          /* sub=vector; a=handler linear c=us d=insns e=suppressed|lost<<31 */
    ST_CR0,          /* a=old CR0 b=new CR0 c=linear EIP d=CS */
    ST_INPUT,        /* sub=1 key/2 mouse; a..d as xlat_workload_input */
    ST_EXEC,         /* sub=0 start/1 end; a..d name (16 chars) e=PSP */
    ST_SVC,          /* sub=full; c=us e=us of shorter services since the last */
    ST_FLUSH,        /* a=bytes c=write us d=sync us e=dropped so far */
    ST_DROP,         /* a=records dropped (ring full) */
    ST_PM32X,        /* after PM32, same key: c=XIP cache accesses d=misses e=link refill us */
    ST_PM32H,        /* after PM32 if any, same key: c=link refills d=VGA calls */
    ST_PM32F,        /* after PM32 if any, same key: c=I/O d=FPU e=system/far calls */
    ST_IRQX,         /* after IRQ: a=handler b=CR0 writes c=XIP accesses d=misses e=INTs */
    ST_TYPES
};
/* Helper calls counted for ST_PM32H */
enum { ST_CNT_REFILL, ST_CNT_VGA, ST_CNT_IO, ST_CNT_FPU, ST_CNT_SYS, ST_CNTS };

/* ST_PM32_SKIP reasons: low values from pm32_enter, 16+ from the cache. */
enum {
    ST_SKIP_MODE = 1, ST_SKIP_MOMENT, ST_SKIP_GATE, ST_SKIP_STACK, ST_SKIP_BEGIN,
    ST_WHY_PRECOND = 16, ST_WHY_WAIT, ST_WHY_COLD, ST_WHY_NOCOMPILE, ST_WHY_IF0,
    ST_WHY_CREDIT, ST_WHY_REJECT, ST_WHY_PASSWRAP, ST_WHY_RUNTIME, ST_WHY_LOOKUP,
    ST_WHY_RANGE, ST_WHY_BUSY, ST_WHY_COVERED
};
/* ST_PM32_COMPILE reject reasons */
enum {
    ST_RJ_OK = 0, ST_RJ_DIRECT, ST_RJ_DECODE, ST_RJ_NATIVE, ST_RJ_DISCOVER,
    ST_RJ_EMIT, ST_RJ_CHANGED
};
/* ST_PM32_EVENT */
enum { ST_EV_CLEAR = 1, ST_EV_MPU_EPOCH, ST_EV_MODEL, ST_EV_REBIND, ST_EV_FLUSH_REQ };

/* Merged into the PSRAM state: written by the PM32 cache, read by the
 * caller of begin()/compile(). */
typedef struct {
    uint8_t why, reject, victims, compact, space, newpass;
    uint8_t pad[2];
} stream_trace_pm32_t;

extern stream_trace_pm32_t *stream_trace_pm32;

/* Reserve the ring (the native span pool has just been reset). */
void stream_trace_reset(void);
/* Only at the EXEC loop: no guest code and no FatFs call in progress.
 * force: write everything now (program exit). */
void stream_trace_poll(bool force);
void stream_trace_rec(unsigned type, unsigned sub, unsigned mode,
                      uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e);
/* An IRQ is being delivered: its vector is not a software INT. */
void stream_trace_irq_delivery(bool on);
/* IRQ delivered with its frame at linear address frame; handler at entry. */
void stream_trace_irq_enter(unsigned vector, uint32_t frame, uint32_t entry,
                            uint32_t retired);
/* IRET about to pop the frame at linear address frame. */
void stream_trace_iret(uint32_t frame, uint32_t retired);
/* A native INT/BIOS handler runs (its nested guest code is marked). */
void stream_trace_native_enter(void);
void stream_trace_native_leave(void);
/* Total time in outermost native handlers and in IRQ handlers (both have
 * their own records): XRIP chunks exclude it. */
uint32_t stream_trace_excl_us(void);
void stream_trace_exec(bool start, uint16_t psp, const char *name);
uint32_t stream_trace_now(void);
/* Count a helper call made by native code (ST_CNT_*); refill time. */
void stream_trace_count(unsigned which);
void stream_trace_refill_us(uint32_t us);
/* Snapshot of the counters around one native PM32 run. */
typedef struct { uint32_t acc, hit, refill_us, cnt[ST_CNTS]; } stream_trace_snap_t;
void stream_trace_snap(stream_trace_snap_t *s);
void stream_trace_pm32_run(const stream_trace_snap_t *before, uint32_t entry, uint32_t exit);

#define ST_REC(type, sub, mode, a, b, c, d, e) \
    stream_trace_rec((type), (sub), (mode), (a), (b), (c), (d), (e))
#define ST_PM32_SET(field, value) \
    do { if (stream_trace_pm32) stream_trace_pm32->field = (uint8_t)(value); } while (0)
#define ST_PM32_GET(field) (stream_trace_pm32 ? stream_trace_pm32->field : 0u)

#else
#define ST_REC(type, sub, mode, a, b, c, d, e) ((void)0)
#define ST_PM32_SET(field, value) ((void)0)
#define ST_PM32_GET(field) 0u
#endif

#endif
