/* Opt-in reference workload capture. No native-code instrumentation.
 * Core 0 only. Store the large tables in the existing PSRAM xlat state. */
#ifndef PM32_WORKLOAD_H
#define PM32_WORKLOAD_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#if XLAT_WORKLOAD_PROFILE
#define PWB_STRIDE 65536u
#define PWB_WINDOWS 32u
#define PWB_STEPS 128u
#define PWB_INPUTS 2048u
#define PWB_MAGIC 0x31425750u /* PWB1, little endian */
enum { PWB_MOUSE = 1, PWB_KEY = 2 };
typedef struct {
    uint32_t ip, retired;
    uint8_t available, segmented, bytes[15], reserved[3];
} pwb_step_t;
typedef struct {
    uint32_t first, us, count;
    pwb_step_t steps[PWB_STEPS];
} pwb_window_t;
typedef struct {
    uint32_t seq, us, kind;
    int32_t a, b, c, d;
} pwb_input_t;
typedef struct {
    uint32_t magic, header_size, window_size, step_size, input_size;
    uint32_t stride, dispatches, windows_seen, kept, inputs, input_lost, psp;
    char name[96];
} pwb_header_t;
typedef struct {
    uint32_t dispatches, windows_seen, active, rng, inputs, input_lost, next_sample;
    pwb_window_t windows[PWB_WINDOWS];
    pwb_input_t input[PWB_INPUTS];
} pwb_state_t;
_Static_assert(sizeof(pwb_step_t)==28u, "PWB1 step layout");
_Static_assert(sizeof(pwb_window_t)==3596u, "PWB1 window layout");
_Static_assert(sizeof(pwb_input_t)==28u, "PWB1 input layout");
_Static_assert(sizeof(pwb_header_t)==144u, "PWB1 header layout");

/* Reservoir sampling of complete chronological windows, not a hot-PC
 * histogram. Select using only the ordinal, never JIT wall-clock costs.
 * A gap in retired identifies a discontinuity (including bulk REP work).
 * The end of a process may leave the last window incomplete. */
static inline void pwb_note(pwb_state_t *p, uint32_t ip, uint32_t retired,
                            const uint8_t *code, unsigned available,
                            unsigned segmented, uint32_t (*clock_us)(void))
{
    const uint32_t seq=p->dispatches++;
    if (!(seq & (PWB_STRIDE-1u))) {
        /* Jitter the sample within each stride to avoid aliasing a periodic
         * guest loop. The first window starts at the first eligible IP. */
        p->rng=p->rng*1664525u+1013904223u;
        p->next_sample=seq+(seq?(p->rng>>16)%(PWB_STRIDE-PWB_STEPS+1u):0u);
    }
    if (seq==p->next_sample) {
        const uint32_t k=++p->windows_seen;
        uint32_t slot=k-1u;
        if(k>PWB_WINDOWS) {
            p->rng=p->rng*1664525u+1013904223u;
            slot=p->rng%k;
        }
        p->active=slot<PWB_WINDOWS?slot+1u:0u;
        if(p->active) {
            pwb_window_t *w=&p->windows[slot];
            w->first=seq; w->us=clock_us(); w->count=0;
        }
    }
    if(!p->active) return;
    pwb_window_t *w=&p->windows[p->active-1u];
    pwb_step_t *s=&w->steps[w->count++];
    *s=(pwb_step_t){.ip=ip,.retired=retired,
                    .available=(uint8_t)(available<15u?available:15u),
                    .segmented=(uint8_t)!!segmented};
    memcpy(s->bytes,code,s->available);
    if(w->count==PWB_STEPS) p->active=0;
}
static inline void pwb_input(pwb_state_t *p,uint32_t us,uint32_t kind,
                             int32_t a,int32_t b,int32_t c,int32_t d)
{
    if(p->inputs==PWB_INPUTS) { ++p->input_lost; return; }
    p->input[p->inputs++]=(pwb_input_t){p->dispatches,us,kind,a,b,c,d};
}
void xlat_workload_note(uint32_t ip,uint32_t retired,const uint8_t *code,
                        unsigned available,unsigned segmented);
void xlat_workload_input(uint32_t us,uint32_t kind,int32_t a,int32_t b,int32_t c,int32_t d);
#endif
#endif
