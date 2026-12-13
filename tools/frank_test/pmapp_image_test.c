/* Host tests: cc -std=c11 -Wall -Wextra -Werror pmapp_image_test.c -o pmapp_test */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include "../../src/compat/frank/pmapp_image.h"

enum { LINK=0x11000000u, BASE=0x11200000u, SR_LINK=0x20000000u, SR_BASE=0x20004000u };
typedef struct { uint8_t bytes[2048]; uint32_t size; int fail; } file;
static int read_at(void *ctx, uint32_t off, void *dst, size_t n)
{
    file *f = ctx;
    assert(n <= 512);
    if (f->fail || off > f->size || n > f->size-off) return -1;
    memcpy(dst, f->bytes+off, n);
    return 0;
}
static void seal(file *f)
{
    uint32_t off = pmapp_u16(f->bytes+8) == 2 ? 84 : 64;
    pmapp_w32(f->bytes+44, pmapp_crc(0, f->bytes+off, f->size-off));
}
static file fixture(unsigned v, unsigned flags, unsigned nrel)
{
    file f = {0};
    uint8_t *h = f.bytes;
    memcpy(h,"PICOIMG",8);
    pmapp_w16(h+8,(uint16_t)v); pmapp_w16(h+10,1);
    h[12]=1; h[13]=(uint8_t)flags; pmapp_w16(h+14,0x2350);
    pmapp_w32(h+16,LINK); pmapp_w32(h+20,32); pmapp_w32(h+24,17);
    pmapp_w32(h+28,1); pmapp_w32(h+36,23); pmapp_w32(h+40,nrel); h[63]=3;
    if (v==2) {
        pmapp_w32(h+64,SR_LINK); pmapp_w32(h+68,16);
        pmapp_w32(h+72,8); pmapp_w32(h+76,8); h[80]=3;
    }
    uint32_t off = v==2 ? 84 : 64;
    uint8_t *p = h+off;
    pmapp_w16(p,0x4770); /* bx lr */
    pmapp_w32(p+4,LINK+9);
    pmapp_w32(p+8,v==2 ? SR_LINK+16 : LINK+32);
    pmapp_w32(p+16,LINK+1);
    pmapp_w32(p+20,0x12345678u);
    const uint32_t r[] = {4,8,16};
    for (unsigned i=0;i<nrel;i++) pmapp_w32(p+32+4*i,r[i]);
    f.size = off+32+nrel*4; seal(&f);
    return f;
}
static pmapp_result load(file *f, const pmapp_plan *p, uint8_t *image, uint32_t base, uint8_t *sr)
{
    uint32_t ho=0,hs=0;
    pmapp_result r = pmapp_load(p,read_at,f,image,128,base,sr,32,SR_BASE,&ho,&hs);
    if (!r) { assert(ho==56); assert(hs==72); }
    return r;
}
static int disk_read(void *ctx, uint32_t off, void *dst, size_t n)
{
    FILE *f = ctx;
#if LONG_MAX < UINT32_MAX
    if (off > LONG_MAX) return -1;
#endif
    return fseek(f, (long)off, SEEK_SET) || fread(dst, 1, n, f) != n ? -1 : 0;
}

/* Exercise the same loader against a real SDK-produced file when supplied.
 * This is an inspection/relocation test, never native execution on the host. */
static int check_file(const char *name)
{
    FILE *f = fopen(name, "rb");
    if (!f) { perror(name); return 1; }
    pmapp_plan p;
    pmapp_result r = PMAPP_IO;
    long n;
    if (fseek(f, 0, SEEK_END) || (n=ftell(f)) < 0 ||
        (unsigned long)n > UINT32_MAX) goto done;
    r = pmapp_probe(disk_read, f, (uint32_t)n, &p);
    if (r) goto done;
    /* Bound host allocations to realistic RP2350 capacities. This is a
     * test-tool limit, not a format restriction or firmware allocator. */
    if (p.min_area > 16u*1024u*1024u || p.sr_mem > 520u*1024u) {
        r=PMAPP_MEMORY; goto done;
    }
    uint8_t *im=malloc(p.min_area), *sr=p.sr_mem ? malloc(p.sr_mem) : NULL;
    if (!im || (p.sr_mem && !sr)) r=PMAPP_MEMORY;
    else {
        uint32_t ho, hs;
        r=pmapp_load(&p,disk_read,f,im,p.min_area,
                     p.reloc_count ? BASE : p.link,sr,p.sr_mem,SR_BASE,&ho,&hs);
        if (!r) printf("%s: APP v%lu image=%lu BSS=%lu SRAM=%lu stack=%lu heap=%lu reloc=%lu: PASS\n",
            name,(unsigned long)p.version,(unsigned long)p.image_size,
            (unsigned long)p.bss_size,(unsigned long)p.sr_mem,
            (unsigned long)p.stack_size,(unsigned long)hs,(unsigned long)p.reloc_count);
    }
    free(im); free(sr);
done:
    fclose(f);
    if (r) fprintf(stderr,"%s: APP validation error %d\n",name,(int)r);
    return r != PMAPP_OK;
}

int main(int argc, char **argv)
{
    assert(pmapp_crc(0,(const uint8_t *)"123456789",9)==0xcbf43926u);
    assert(pmapp_crc(pmapp_crc(0,(const uint8_t *)"1234",4),(const uint8_t *)"56789",5)==0xcbf43926u);
    uint8_t image[128], sr[32]; pmapp_plan p;
    file f=fixture(1,0,3);
    assert(pmapp_probe(read_at,&f,f.size,&p)==PMAPP_OK);
    assert(p.min_area==80 && p.stack_size==49152 && p.image_align==8 && p.image_off==64);
    memset(image,0xcc,sizeof image);
    assert(load(&f,&p,image,BASE,sr)==PMAPP_OK);
    assert(pmapp_u32(image+4)==BASE+9 && pmapp_u32(image+8)==BASE+32);
    assert(pmapp_u32(image+16)==BASE+1 && pmapp_u32(image+20)==0x12345678u);
    for (unsigned i=32;i<49;i++) assert(image[i]==0);
    assert(image[49]==0xcc && image[127]==0xcc);
    f=fixture(2,PMAPP_FLAG_PSRAM,3);
    assert(pmapp_probe(read_at,&f,f.size,&p)==PMAPP_OK && p.sr_mem==16 && p.image_off==84);
    memset(sr,0xcc,sizeof sr);
    assert(load(&f,&p,image,BASE,sr)==PMAPP_OK);
    assert(pmapp_u32(image+8)==SR_BASE+16);
    assert(pmapp_u32(sr)==BASE+1 && pmapp_u32(sr+4)==0x12345678u);
    for (unsigned i=8;i<16;i++) assert(sr[i]==0);
    assert(sr[16]==0xcc);
    /* SRAM part's stored address may itself refer back into SRAM. */
    pmapp_w32(f.bytes+84+16,SR_LINK+1); seal(&f);
    assert(!pmapp_probe(read_at,&f,f.size,&p));
    assert(!load(&f,&p,image,BASE,sr) && pmapp_u32(sr)==SR_BASE+1);
    f=fixture(1,PMAPP_FLAG_MOVT,1);
    /* movt r3,#0x1100: preserve register bits; relocate by +/-64 KiB. */
    pmapp_w16(f.bytes+64+4,0xf2c1); pmapp_w16(f.bytes+64+6,0x1300);
    pmapp_w32(f.bytes+64+32,0x10000004u); seal(&f);
    assert(!pmapp_probe(read_at,&f,f.size,&p) && p.image_align==65536);
    assert(!load(&f,&p,image,LINK+65536,sr)); assert(pmapp_u16(image+6)==0x1301);
    assert(!load(&f,&p,image,LINK-65536,sr)); assert(pmapp_u16(image+6)==0x03ff && pmapp_u16(image+4)==0xf2c1);
    assert(load(&f,&p,image,LINK+8,sr)==PMAPP_MEMORY);
    f.bytes[64+4]=0; seal(&f); assert(!pmapp_probe(read_at,&f,f.size,&p));
    assert(load(&f,&p,image,BASE,sr)==PMAPP_RELOC);
    f=fixture(1,0,3); assert(!pmapp_probe(read_at,&f,f.size,&p)); f.bytes[64+24]^=1;
    assert(load(&f,&p,image,BASE,sr)==PMAPP_CRC);
    f=fixture(1,0,3); pmapp_w32(f.bytes+64+36,5); seal(&f);
    assert(!pmapp_probe(read_at,&f,f.size,&p)); assert(load(&f,&p,image,BASE,sr)==PMAPP_RELOC);
    f=fixture(1,0,3); pmapp_w32(f.bytes+64+40,0x20000010); seal(&f);
    assert(!pmapp_probe(read_at,&f,f.size,&p)); assert(load(&f,&p,image,BASE,sr)==PMAPP_RELOC);
    f=fixture(1,0,3); pmapp_w32(f.bytes+64+40,30); seal(&f);
    assert(!pmapp_probe(read_at,&f,f.size,&p)); assert(load(&f,&p,image,BASE,sr)==PMAPP_RELOC);
    f=fixture(1,0,0); assert(!pmapp_probe(read_at,&f,f.size,&p));
    assert(load(&f,&p,image,BASE,sr)==PMAPP_UNSUPPORTED); assert(!load(&f,&p,image,LINK,sr));
    f=fixture(2,PMAPP_FLAG_MOVT,3); assert(pmapp_probe(read_at,&f,f.size,&p)==PMAPP_UNSUPPORTED);
    f=fixture(2,0,3); pmapp_w32(f.bytes+68,24); pmapp_w32(f.bytes+72,16);
    assert(pmapp_probe(read_at,&f,f.size,&p)==PMAPP_RANGE);
    f=fixture(1,0,3); pmapp_w32(f.bytes+24,UINT32_MAX);
    assert(pmapp_probe(read_at,&f,f.size,&p)==PMAPP_RANGE);
    f=fixture(1,0,3); pmapp_w32(f.bytes+40,UINT32_MAX);
    assert(pmapp_probe(read_at,&f,f.size,&p)==PMAPP_RANGE);
    f=fixture(1,0,3); pmapp_w32(f.bytes+32,UINT32_MAX);
    assert(pmapp_probe(read_at,&f,f.size,&p)==PMAPP_RANGE);
    f=fixture(1,0,3); pmapp_w32(f.bytes+28,32);
    assert(pmapp_probe(read_at,&f,f.size,&p)==PMAPP_RANGE);
    f=fixture(1,0,3); assert(pmapp_probe(read_at,&f,f.size-1,&p)==PMAPP_FORMAT);
    assert(pmapp_probe(read_at,&f,f.size+1,&p)==PMAPP_FORMAT);
    f.fail=1; assert(pmapp_probe(read_at,&f,f.size,&p)==PMAPP_IO);
    puts("PicoMite APP image v1/v2: PASS");
    int failed=0;
    for (int i=1;i<argc;i++) failed |= check_file(argv[i]);
    return failed;
}
