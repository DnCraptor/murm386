/* Opt-in reference workload capture (PWB2), all guest modes.
 * XLAT_WORKLOAD_PROFILE only: XRIP executes every guest instruction (RM16
 * and PM32 JIT entry are off), and each dispatch passes through
 * wl_step(). The state lives in its own PSRAM span (workload.c); the
 * sampling core below is plain C so a host test can drive it.
 *
 * What it keeps per program interval (between two DOS exits):
 *  - exact counters: dispatches by mode and IRQ context, REP/bulk retired
 *    gaps, software INTs by vector and mode, hardware IRQs by vector with
 *    the instructions each handler took, CR0.PE switches, port I/O;
 *  - background windows: 128 consecutive dispatches out of every 65536,
 *    reservoir-sampled, in all modes and contexts;
 *  - whole IRQ traces: every dispatch of a sampled hardware IRQ handler,
 *    from delivery to the matching IRET (or a cap), reservoir-sampled;
 *  - a code dictionary: the instruction bytes of every recorded step;
 *  - keyboard/mouse input with the dispatch ordinal.
 * Steps are pre-dispatch: a faulting instruction may appear. */
#ifndef WORKLOAD_H
#define WORKLOAD_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define WL_MAGIC 0x32425750u /* PWB2, little endian */
#define WL_STRIDE 65536u
#define WL_STEPS 128u
#define WL_WINDOWS 48u
#define WL_TRACES 4u        /* at most; fewer if PSRAM is short */
#define WL_TRACE_STEPS 6144u
#define WL_DICT 8192u       /* power of two, at most 65535 */
#define WL_INPUTS 1024u
#define WL_NEST 8u
#define WL_PORTS 1024u      /* port & 0x3ff; others counted apart */
#define WL_HIST 20u         /* log2 buckets */
#define WL_LOST_US 200000u  /* an IRQ without its IRET: given up */
#define WL_NO_CODE 0xffffu

/* mode byte: bits 1:0 machine mode; flags above. */
enum { WL_RM, WL_V86, WL_PM16, WL_PM32 };
#define WL_M_SEGDATA 0x04u  /* protected mode, ES/SS/DS base not all zero */
#define WL_M_STACK32 0x08u
#define WL_M_CSBASE  0x10u  /* protected mode, CS base not zero */
#define WL_M_PAGED   0x20u
enum { WL_MOUSE = 1, WL_KEY = 2 };

typedef struct {            /* one dispatch */
    uint16_t code;          /* dictionary index or WL_NO_CODE */
    uint8_t mode;
    uint8_t depth;          /* hardware IRQ nesting, saturated at 255 */
    uint32_t retired;       /* XRIP counter before dispatch */
} wl_step_t;
typedef struct {            /* distinct instruction */
    uint32_t linear, eip;
    uint16_t cs;
    uint8_t mode, len;      /* len 0: bytes not readable directly */
    uint8_t bytes[15], pad;
} wl_code_t;
typedef struct {
    uint32_t first, us, count, pad;
    wl_step_t steps[WL_STEPS];
} wl_window_t;
typedef struct {
    uint32_t seq, us, end_us, count;   /* count steps kept */
    uint32_t insns, vector, flags, pad; /* insns: dispatches to the IRET */
    wl_step_t steps[WL_TRACE_STEPS];
} wl_trace_t;
#define WL_T_TRUNCATED 1u
#define WL_T_LOST 2u
#define WL_T_DONE 4u
typedef struct {
    uint32_t seq, us, kind;
    int32_t a, b, c, d;
} wl_input_t;
typedef struct {
    uint64_t dispatch[4][2];          /* mode x (main, in IRQ) */
    uint64_t rep_n[4][2][WL_HIST];    /* retired gaps of n>1: count by log2(n) */
    uint64_t rep_sum[4][2][WL_HIST];  /* and their retired total */
    uint32_t ints[256][4];            /* software INT by vector, mode */
    uint32_t irq_n[256], irq_native[256], irq_lost[256];
    uint64_t irq_insns[256], irq_us[256];
    uint32_t irq_hist[256][WL_HIST];  /* dispatches per depth-0 handler */
    uint32_t cr0_pe[2][2];            /* (main, IRQ) x (to real, to protected) */
    uint32_t cr0_other[2];
    uint32_t io[WL_PORTS][2];         /* (in, out) */
    uint32_t io_far[2];
    uint32_t dict_used, dict_full;
} wl_counts_t;
typedef struct {
    uint32_t magic, header_size, counts_size, code_size, window_size, trace_size,
             step_size, input_size, stride, traces;
    uint32_t dispatches_lo, dispatches_hi, windows_seen, windows_kept,
             irqs_seen, traces_kept, codes, inputs, input_lost, psp;
    char name[96];
} wl_header_t;
_Static_assert(sizeof(wl_step_t)==8u, "PWB2 step");
_Static_assert(sizeof(wl_code_t)==28u, "PWB2 code");
_Static_assert(sizeof(wl_header_t)==176u, "PWB2 header");

typedef struct {
    /* sampling state */
    uint64_t dispatches;
    uint32_t rng, next_sample, windows_seen, active, irqs_seen;
    uint32_t inputs, input_lost, last_retired;
    uint8_t last_mode, last_ctx, have_last, depth;
    uint32_t frame[WL_NEST], d0_us;
    uint64_t d0_dispatch;
    uint8_t vec0, d0_guest;
    int32_t recording;                /* trace slot + 1, or 0 */
    uint32_t traces;                  /* slots available */
    uint32_t lost_check;
    wl_counts_t n;
    uint16_t hash[WL_DICT];           /* entry + 1 */
    wl_code_t code[WL_DICT];
    wl_window_t windows[WL_WINDOWS];
    wl_input_t input[WL_INPUTS];
    wl_trace_t trace[];               /* traces */
} wl_state_t;

static inline uint32_t wl_rand(wl_state_t *p)
{
    p->rng=p->rng*1664525u+1013904223u;
    return p->rng>>8;
}
static inline unsigned wl_log2(uint32_t v)
{
    unsigned b=0;
    while(v>1u && b<WL_HIST-1u) { v>>=1; ++b; }
    return b;
}
/* Instruction bytes into the dictionary (bytes may have changed: SMC). */
static inline uint16_t wl_code(wl_state_t *p, uint32_t linear, uint32_t eip, uint16_t cs,
                               uint8_t mode, const uint8_t *code, unsigned len)
{
    if(len>15u) len=15u;
    uint32_t h=(linear*2654435761u)>>19;   /* 13 bits: WL_DICT */
    for(unsigned probe=0;probe<16u;++probe) {
        const uint32_t k=(h+probe)&(WL_DICT-1u);
        const unsigned e=p->hash[k];
        if(!e) {
            if(p->n.dict_used==WL_DICT) break;
            const unsigned i=p->n.dict_used++;
            wl_code_t *c=&p->code[i];
            *c=(wl_code_t){.linear=linear,.eip=eip,.cs=cs,.mode=mode,.len=(uint8_t)len};
            if(len) memcpy(c->bytes,code,len);
            p->hash[k]=(uint16_t)(i+1u);
            return (uint16_t)i;
        }
        const wl_code_t *c=&p->code[e-1u];
        if(c->linear==linear && c->eip==eip && c->cs==cs && c->mode==mode && c->len==len &&
           (!len || !memcmp(c->bytes,code,len)))
            return (uint16_t)(e-1u);
    }
    ++p->n.dict_full;
    return WL_NO_CODE;
}
/* One dispatch. code/len: directly readable bytes at linear (len 0: none). */
static inline void wl_note(wl_state_t *p, uint32_t linear, uint32_t eip, uint16_t cs,
                           uint8_t mode, uint32_t retired, const uint8_t *code, unsigned len,
                           uint32_t (*clock_us)(void))
{
    const unsigned m=mode&3u, ctx=p->depth?1u:0u;
    /* A retired gap belongs to the previous instruction (REP, bulk paths). */
    if(p->have_last) {
        const uint32_t gap=retired-p->last_retired;
        if(gap>1u) {
            const unsigned b=wl_log2(gap-1u);
            ++p->n.rep_n[p->last_mode][p->last_ctx][b];
            p->n.rep_sum[p->last_mode][p->last_ctx][b]+=gap-1u;
        }
    }
    p->have_last=1; p->last_retired=retired; p->last_mode=(uint8_t)m; p->last_ctx=(uint8_t)ctx;
    const uint64_t seq=p->dispatches++;
    ++p->n.dispatch[m][ctx];
    if(p->depth && !(++p->lost_check&4095u) &&
       (int32_t)(clock_us()-p->d0_us)>(int32_t)WL_LOST_US) {
        /* No matching IRET (a handler that switched stacks for good). */
        ++p->n.irq_lost[p->vec0];
        if(p->recording) {
            p->trace[p->recording-1].flags|=WL_T_LOST;
            p->recording=0;
        }
        p->depth=0;
    }
    if(!(seq&(WL_STRIDE-1u)))
        p->next_sample=(uint32_t)seq+(seq?wl_rand(p)%(WL_STRIDE-WL_STEPS+1u):0u);
    if((uint32_t)seq==p->next_sample) {
        const uint32_t k=++p->windows_seen;
        uint32_t slot=k-1u;
        if(k>WL_WINDOWS) slot=wl_rand(p)%k;
        p->active=slot<WL_WINDOWS?slot+1u:0u;
        if(p->active) {
            wl_window_t *w=&p->windows[slot];
            w->first=(uint32_t)seq; w->us=clock_us(); w->count=0;
        }
    }
    wl_trace_t *t=p->recording?&p->trace[p->recording-1]:NULL;
    if(!p->active && !t) return;
    const wl_step_t s={.code=wl_code(p,linear,eip,cs,mode,code,len),.mode=mode,
                       .depth=p->depth,.retired=retired};
    if(p->active) {
        wl_window_t *w=&p->windows[p->active-1u];
        w->steps[w->count++]=s;
        if(w->count==WL_STEPS) p->active=0;
    }
    if(t) {
        if(t->count<WL_TRACE_STEPS) t->steps[t->count++]=s;
        else t->flags|=WL_T_TRUNCATED;
    }
}
/* After a hardware IRQ was delivered. guest: a guest handler runs (not a
 * native hook). frame: SS base + SP after the delivery. */
static inline void wl_irq(wl_state_t *p, unsigned vector, int guest, uint32_t frame,
                          uint32_t (*clock_us)(void))
{
    vector&=255u;
    ++p->n.irq_n[vector];
    if(!guest) { ++p->n.irq_native[vector]; return; }
    const unsigned k=p->depth;
    if(k<WL_NEST) p->frame[k]=frame;
    if(!k) {
        p->vec0=(uint8_t)vector; p->d0_us=clock_us(); p->d0_dispatch=p->dispatches;
        p->lost_check=0;
        const uint32_t i=++p->irqs_seen;
        uint32_t slot=i-1u;
        if(i>p->traces) slot=p->traces?wl_rand(p)%i:i;
        if(slot<p->traces) {
            wl_trace_t *t=&p->trace[slot];
            t->seq=(uint32_t)p->dispatches; t->us=p->d0_us; t->end_us=0; t->count=0;
            t->insns=0; t->vector=vector; t->flags=0;
            p->recording=(int32_t)slot+1;
        } else p->recording=0;
    }
    if(k<255u) p->depth=(uint8_t)(k+1u);
}
/* IRET: closes the innermost IRQ if its frame matches. */
static inline void wl_iret(wl_state_t *p, uint32_t frame, uint32_t (*clock_us)(void))
{
    if(!p->depth) return;
    const unsigned k=p->depth-1u;
    if(k<WL_NEST && p->frame[k]!=frame) return;
    p->depth=(uint8_t)k;
    if(k) return;
    const uint32_t now=clock_us();
    const uint64_t insns=p->dispatches-p->d0_dispatch;
    p->n.irq_insns[p->vec0]+=insns;
    p->n.irq_us[p->vec0]+=now-p->d0_us;
    ++p->n.irq_hist[p->vec0][wl_log2((uint32_t)(insns>0xffffffffu?0xffffffffu:insns))];
    if(p->recording) {
        wl_trace_t *t=&p->trace[p->recording-1];
        t->end_us=now; t->insns=(uint32_t)insns; t->flags|=WL_T_DONE;
        p->recording=0;
    }
}
static inline void wl_int(wl_state_t *p, unsigned vector, unsigned mode)
{
    ++p->n.ints[vector&255u][mode&3u];
}
static inline void wl_cr0(wl_state_t *p, uint32_t old, uint32_t value)
{
    const unsigned ctx=p->depth?1u:0u;
    if((old^value)&1u) ++p->n.cr0_pe[ctx][value&1u];
    else if(old!=value) ++p->n.cr0_other[ctx];
}
static inline void wl_io(wl_state_t *p, unsigned port, int out)
{
    if(port<WL_PORTS) ++p->n.io[port][out?1:0];
    else ++p->n.io_far[out?1:0];
}
static inline void wl_input(wl_state_t *p, uint32_t us, uint32_t kind,
                            int32_t a, int32_t b, int32_t c, int32_t d)
{
    if(p->inputs==WL_INPUTS) { ++p->input_lost; return; }
    p->input[p->inputs++]=(wl_input_t){(uint32_t)p->dispatches,us,kind,a,b,c,d};
}
/* Fresh interval: keep slot count, drop everything else. */
static inline void wl_clear(wl_state_t *p)
{
    const uint32_t traces=p->traces, rng=p->rng;
    memset(p,0,offsetof(wl_state_t,trace));
    p->traces=traces; p->rng=rng;
    for(uint32_t i=0;i<traces;++i) p->trace[i].count=p->trace[i].flags=0;
}
static inline size_t wl_state_size(uint32_t traces)
{
    return offsetof(wl_state_t,trace)+traces*sizeof(wl_trace_t);
}
static inline uint32_t wl_traces_kept(const wl_state_t *p)
{
    return p->irqs_seen<p->traces?p->irqs_seen:p->traces;
}
static inline uint32_t wl_windows_kept(const wl_state_t *p)
{
    return p->windows_seen<WL_WINDOWS?p->windows_seen:WL_WINDOWS;
}
/* One frame, in file order: header, counts, dictionary, windows kept,
 * traces kept (each only up to its steps), inputs. put: 0 on failure. */
typedef int (*wl_put_t)(void *ctx, const void *data, size_t size);
static inline int wl_serialize(const wl_state_t *p, uint16_t psp, const char *name,
                               wl_put_t put, void *ctx)
{
    const uint32_t traces=wl_traces_kept(p), windows=wl_windows_kept(p);
    wl_header_t h={
        .magic=WL_MAGIC,.header_size=sizeof(h),.counts_size=sizeof(wl_counts_t),
        .code_size=sizeof(wl_code_t),.window_size=sizeof(wl_window_t),
        .trace_size=sizeof(wl_trace_t),.step_size=sizeof(wl_step_t),
        .input_size=sizeof(wl_input_t),.stride=WL_STRIDE,.traces=p->traces,
        .dispatches_lo=(uint32_t)p->dispatches,.dispatches_hi=(uint32_t)(p->dispatches>>32),
        .windows_seen=p->windows_seen,.windows_kept=windows,.irqs_seen=p->irqs_seen,
        .traces_kept=traces,.codes=p->n.dict_used,.inputs=p->inputs,
        .input_lost=p->input_lost,.psp=psp};
    strncpy(h.name,name,sizeof(h.name)-1u);
    int ok=put(ctx,&h,sizeof(h)) && put(ctx,&p->n,sizeof(p->n)) &&
           put(ctx,p->code,h.codes*sizeof(wl_code_t)) &&
           put(ctx,p->windows,windows*sizeof(wl_window_t));
    for(uint32_t i=0;ok && i<traces;++i)
        ok=put(ctx,&p->trace[i],offsetof(wl_trace_t,steps)+p->trace[i].count*sizeof(wl_step_t));
    return ok && put(ctx,p->input,p->inputs*sizeof(wl_input_t));
}

#if XLAT_WORKLOAD_PROFILE && !defined(XLAT_HOST_TEST)
/* Firmware glue (workload.c). */
void workload_reset(void);
void workload_step(uint32_t linear, uint32_t eip, uint16_t cs, uint8_t mode, uint32_t retired,
                   const uint8_t *code, unsigned len);
void workload_irq(unsigned vector, int guest, uint32_t frame);
void workload_iret(uint32_t frame);
void workload_int(unsigned vector, unsigned mode);
void workload_cr0(uint32_t old, uint32_t value);
void workload_io(unsigned port, int out);
void workload_input(uint32_t us, uint32_t kind, int32_t a, int32_t b, int32_t c, int32_t d);
void workload_dump(uint16_t psp, const char *name);
#endif
#endif
