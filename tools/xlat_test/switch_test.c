#include "xlat_image_switch.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void yes(const uint8_t *p, unsigned n, uint16_t ip, unsigned table, unsigned count)
{
    xlat_image_switch_t sw;
    assert(image_switch_match(p,n,ip,&sw));
    assert(sw.table == table && sw.count == count && sw.dispatch_end == ip+n);
    for (unsigned i=0; i<n; ++i)
        assert(!image_switch_match(p,i,ip,&sw));
}

int main(void)
{
    const uint8_t a[]={0x3d,0x0b,0,0x77,0x79,0x03,0xc0,0x93,0x2e,0xff,0xa7,0x2a,0x5a};
    const uint8_t b[]={0x3d,4,0,0x76,3,0xe9,0x84,0,0x03,0xc0,0x93,0x2e,0xff,0xa7,0xfa,0x4c};
    const uint8_t c[]={0x83,0xfb,3,0x0f,0x87,0x40,0,0xd1,0xe3,0x2e,0xff,0x67,0x70};
    const uint8_t d[]={0x81,0xfa,7,0,0x76,2,0xeb,0x50,0x8b,0xf2,0xc1,0xe6,1,0x2e,0xff,0xa4,0x00,0x80};
    const uint8_t e[]={0x83,0xff,1,0x77,0x20,0x01,0xff,0x2e,0xff,0x25};
    yes(a,sizeof(a),0x59c4,0x5a2a,12);
    yes(b,sizeof(b),0x4c78,0x4cfa,5);
    yes(c,sizeof(c),0x200,0x70,4);
    yes(d,sizeof(d),0x200,0x8000,8);
    yes(e,sizeof(e),0x200,0,2);
    xlat_image_switch_t sw;
    uint8_t mut[sizeof(a)];
    memcpy(mut,a,sizeof(a)); mut[4]=1; assert(!image_switch_match(mut,sizeof(mut),0x59c4,&sw));
    memcpy(mut,a,sizeof(a)); mut[10]=0x97; assert(!image_switch_match(mut,sizeof(mut),0x59c4,&sw));
    memcpy(mut,a,sizeof(a)); mut[12]=0xff; mut[11]=0xff; assert(!image_switch_match(mut,sizeof(mut),0x59c4,&sw));
    memcpy(mut,a,sizeof(a)); mut[11]=0xc4; mut[12]=0x59; assert(!image_switch_match(mut,sizeof(mut),0x59c4,&sw));
    memcpy(mut,a,sizeof(a)); mut[2]=0x80; assert(!image_switch_match(mut,sizeof(mut),0x59c4,&sw));
    assert(!image_switch_match(a,sizeof(a),0xfff8,&sw));
    /* Deterministic malformed/truncated input fuzz, including every length. */
    uint32_t rng=1;
    for (unsigned i=0;i<100000u;++i) {
        uint8_t p[24];
        for(unsigned j=0;j<sizeof(p);++j){rng=rng*1664525u+1013904223u;p[j]=rng>>24;}
        if(i&1u){memcpy(p,a,sizeof(a));p[(rng>>8)%sizeof(a)]=(uint8_t)rng;}
        unsigned n=(rng>>16)%25u; uint16_t ip=(uint16_t)(rng>>8);
        if(image_switch_match(p,n,ip,&sw)) {
            assert(sw.dispatch_end<=0x10000u && sw.dispatch_end<=ip+n);
            assert(sw.count && (uint32_t)sw.table+2u*sw.count<=0x10000u);
        }
    }
    puts("switch discovery: encodings, truncation, bounds and 100000 malformed inputs OK");
}
