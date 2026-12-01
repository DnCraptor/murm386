/* Differential planner test against exhaustive gap windows, and byte-exact
 * overlapping relocation test. No firmware, MMIO or ARM execution needed. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pm32_compact.h"
#define MAX_N 256u
static uint32_t rng=0x1934abcdu;
static uint32_t next(void)
{
    rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; return rng;
}
static pm32_gap_t gap_at(const void *context,unsigned n,unsigned i)
{
    (void)n;
    return ((const pm32_gap_t *)context)[i];
}
static bool exhaustive(const pm32_gap_t *g,unsigned n,uint32_t need,
                       uint32_t cap,pm32_compact_plan_t *out)
{
    bool found=false;
    for(unsigned l=0;l<=n;l++) {
        uint32_t f=0,m=0;
        for(unsigned r=l;r<=n;r++) {
            f+=g[r].free_bytes;
            if(f>=need && m<=cap && (!found || m<out->moved ||
               (m==out->moved && r-l<out->right-out->left))) {
                *out=(pm32_compact_plan_t){l,r,m}; found=true;
            }
            m+=g[r].following_bytes;
        }
    }
    return found;
}
static void check(const pm32_gap_t *g,unsigned n,uint32_t need,uint32_t cap)
{
    pm32_compact_plan_t a={0},b={0};
    bool ok=pm32_compact_plan(n,need,cap,g,gap_at,&a);
    assert(ok==exhaustive(g,n,need,cap,&b));
    if(ok) {
        assert(a.left<=a.right && a.right<=n);
        assert(a.moved==b.moved && a.right-a.left==b.right-b.left);
        uint32_t f=0,m=0;
        for(unsigned i=a.left;i<=a.right;i++) {
            f+=g[i].free_bytes;
            if(i<a.right) m+=g[i].following_bytes;
        }
        assert(f>=need && m==a.moved && m<=cap);
    }
}
int main(void)
{
    pm32_gap_t g[MAX_N+1u];
    /* All binary gap patterns, different region sizes, all small needs and
     * move limits. Includes empty layouts, zero gaps, and a tail-only gap. */
    unsigned exact=0;
    for(unsigned n=0;n<=8;n++) for(unsigned mask=0;mask<(1u<<(n+1u));mask++) {
        for(unsigned i=0;i<=n;i++)
            g[i]=(pm32_gap_t){(mask&(1u<<i))?4u:0u,i<n?4u*(i%3u+1u):0u};
        for(unsigned need=4;need<=40;need+=4) for(unsigned cap=0;cap<=40;cap+=4) {
            check(g,n,need,cap); ++exact;
        }
    }
    for(unsigned t=0;t<20000;t++) {
        unsigned n=next()%(MAX_N+1u);
        for(unsigned i=0;i<=n;i++)
            g[i]=(pm32_gap_t){(next()%65u)*4u,i<n?(next()%1024u+1u)*4u:0u};
        check(g,n,(next()%4096u+1u)*4u,(next()%16385u)*4u);
    }
    _Alignas(4) uint8_t actual[2048],expected[2048],original[2048];
    for(unsigned i=0;i<sizeof(original);i++) original[i]=(uint8_t)next();
    unsigned copies=0;
    for(unsigned distance=4;distance<=256;distance+=4)
        for(unsigned n=4;n<=1024;n+=4) {
            memcpy(actual,original,sizeof(actual)); memcpy(expected,original,sizeof(expected));
            memmove(expected+128,expected+128+distance,n);
            pm32_move_down(actual+128,actual+128+distance,n);
            assert(!memcmp(actual,expected,sizeof(actual))); ++copies;
        }
    printf("PM32 compaction: %u exhaustive patterns, 20000 random layouts, %u moves OK\n",exact,copies);
    return 0;
}
