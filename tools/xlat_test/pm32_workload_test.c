#define XLAT_WORKLOAD_PROFILE 1
#include "pm32_workload.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t tick;
static uint32_t clock_us(void) { return ++tick; }
int main(void) {
    pwb_state_t *p=calloc(1,sizeof(*p)); assert(p);
    uint8_t code[15]={0x90,0xc3};
    for(uint32_t i=0;i<100u*PWB_STRIDE+27u;++i)
        pwb_note(p,i,i,code,i%15u+1u,i&1u,clock_us);
    assert(p->dispatches==100u*PWB_STRIDE+27u && p->windows_seen>=100 && p->windows_seen<=101);
    for(unsigned i=0;i<PWB_WINDOWS;++i) {
        pwb_window_t *w=&p->windows[i];
        assert(w->count>0 && w->count<=PWB_STEPS && w->first%PWB_STRIDE<=PWB_STRIDE-PWB_STEPS);
        for(unsigned j=0;j<w->count;++j) {
            pwb_step_t *s=&w->steps[j];
            assert(s->ip==w->first+j && s->retired==s->ip && s->segmented==(s->ip&1));
            assert(s->available==s->ip%15u+1u && s->bytes[0]==0x90);
        }
        for(unsigned k=0;k<i;++k) assert(w->first/PWB_STRIDE!=p->windows[k].first/PWB_STRIDE);
    }
    for(unsigned i=0;i<PWB_INPUTS+17u;++i) pwb_input(p,i,PWB_MOUSE,-1,2,0,1);
    assert(p->inputs==PWB_INPUTS && p->input_lost==17);
    pwb_header_t h={PWB_MAGIC,sizeof(h),sizeof(pwb_window_t),sizeof(pwb_step_t),sizeof(pwb_input_t),PWB_STRIDE,p->dispatches,p->windows_seen,PWB_WINDOWS,p->inputs,p->input_lost,0x1234,"TEST"};
    FILE *f=fopen("test.bin","wb"); assert(f);
    assert(fwrite(&h,sizeof(h),1,f)==1);
    assert(fwrite(p->windows,sizeof(pwb_window_t),PWB_WINDOWS,f)==PWB_WINDOWS);
    assert(fwrite(p->input,sizeof(pwb_input_t),p->inputs,f)==p->inputs);
    assert(!fclose(f));
    printf("state=%zu; capture test OK\n",sizeof(*p)); free(p); return 0;
}
