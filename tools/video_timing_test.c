/* Host test: cc -std=c11 -Wall -Wextra -Werror tools/video_timing_test.c -o timing-test && ./timing-test */
#include "../drivers/video_timing.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#define ROW(p,w,h,fp,hs,bp,vf,vs,vb,pos,div) {p,w,h,fp,hs,bp,vf,vs,vb,pos,div}
typedef struct { unsigned p,w,h,fp,hs,bp,vf,vs,vb,pos,div; } row;
static const row hstx[] = { MURM_TIMING_640_HSTX(ROW), MURM_TIMING_800_72(ROW), MURM_TIMING_800_60_HSTX(ROW) };
static const row pio[] = { MURM_TIMING_800_72(ROW), MURM_TIMING_800_60_VESA(ROW), MURM_TIMING_800_60_VGA(ROW), MURM_TIMING_800_60_DVI(ROW) };
static unsigned ht(row r) { return r.w+r.fp+r.hs+r.bp; }
static unsigned vt(row r) { return r.h+r.vf+r.vs+r.vb; }
static double refresh(row r) { return (double)r.p/ht(r)/vt(r); }
int main(void) {
    assert(ht(hstx[0])==800 && vt(hstx[0])==525);
    assert(ht(hstx[1])==1040 && vt(hstx[1])==666);
    assert(ht(hstx[2])==1344 && vt(hstx[2])==625);
    for (unsigned i=0;i<3;++i) {
        row r=hstx[i];
        assert(504000000u/r.div/5u==r.p);
        assert(r.hs>=44 && r.bp>=10 && r.w<=800);
    }
    for (unsigned i=0;i<4;++i) {
        row r=pio[i];
        assert(!(vt(r)&1u)); /* line parity survives frame wrap */
        assert(r.pos && !(ht(r)&3u) && !((r.hs+r.bp)&3u));
        assert(2*ht(r)<=3200); /* VGA storage, unchanged */
        if (i!=2) {
            assert(!(ht(r)&7u) && !((r.hs+r.bp)&7u));
            assert(ht(r)/2<=528); /* DVI slot size, unchanged */
        }
        assert(refresh(r)>59.8 && refresh(r)<73.0);
        printf("PIO %u x %u, total %u x %u: %.3f Hz\n",r.w,r.h,ht(r),vt(r),refresh(r));
    }
    assert(252000000u%pio[2].p==0 && 378000000u%pio[2].p==0 && 504000000u%pio[2].p==0);
    assert((uint64_t)pio[3].p*15==504000000u);
    puts("video timing PASS");
    return 0;
}
