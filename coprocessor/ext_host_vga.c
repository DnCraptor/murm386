#include "ext_host_vga.h"
#include "ext_host_client.h"
#include "svga_rpc.h"
#include <string.h>

/* SLAVE is authoritative for guest reads. Local side effects are retained
 * for the temporary monitor. No local VRAM pointer crosses the RPC ABI. */
uint32_t ext_host_vga_io_read(VGAState *s,uint32_t addr) {
    if (addr<EXT_VGA_PORT_BASE || addr>=EXT_VGA_PORT_BASE+EXT_VGA_PORT_COUNT)
        return vga_ioport_read(s,addr);
    uint8_t p=(uint8_t)(addr-EXT_VGA_PORT_BASE),r;
    ext_host_sync(EXT_FN_VGA_IO_READ8,&p,1,&r,1);
    (void)vga_ioport_read(s,addr);
    return r;
}
void ext_host_vga_io_write(VGAState *s,uint32_t addr,uint32_t value) {
    if (addr>=EXT_VGA_PORT_BASE && addr<EXT_VGA_PORT_BASE+EXT_VGA_PORT_COUNT) {
        uint8_t p[2]={(uint8_t)(addr-EXT_VGA_PORT_BASE),(uint8_t)value};
        ext_host_sync(EXT_FN_VGA_IO_WRITE8,p,sizeof p,NULL,0);
    }
    vga_ioport_write(s,addr,value);
}
uint32_t ext_host_vbe_read(VGAState *s,uint32_t offset) {
    uint8_t p=(uint8_t)offset,r[2];
    ext_host_sync(EXT_FN_VBE_READ16,&p,1,r,sizeof r);
    /* Until the HOST profile is separated from its local 256 KiB mirror,
     * advertise only that capacity. The native BIOS is still banked. */
    if (offset==1 && s->vbe_index==VBE_DISPI_INDEX_VIDEO_MEMORY_64K)
        return vbe_read(s,offset);
    return ext_get16(r);
}
void ext_host_vbe_write(VGAState *s,uint32_t offset,uint32_t value) {
    if (offset==1 && s->vbe_index==VBE_DISPI_INDEX_BANK)
        value &= ((unsigned)s->vga_ram_size>>16)-1u;
    if (offset==1 && s->vbe_index==VBE_DISPI_INDEX_ENABLE)
        value &= ~VBE_DISPI_LFB_ENABLED;
    uint8_t p[3]={(uint8_t)offset};
    ext_put16(p+1,(uint16_t)value);
    ext_host_sync(EXT_FN_VBE_WRITE16,p,sizeof p,NULL,0);
    vbe_write(s,offset,value);
}

enum { APERTURE=0x20000u, WRITE_BYTES=EXT_RPC_PAYLOAD-3 };
uint8_t ext_host_vga_mem_read(VGAState *s,uint32_t addr) {
    uint8_t p[4],r;
    addr &= APERTURE-1u;
    ext_put24(p,addr); p[3]=1;
    ext_host_sync(EXT_FN_VGA_MEM_READ,p,sizeof p,&r,1);
    (void)vga_mem_read(s,addr);
    return r;
}
void ext_host_vga_mem_write(VGAState *s,uint32_t addr,uint8_t value) {
    uint8_t p[4];
    addr &= APERTURE-1u;
    ext_put24(p,addr);p[3]=value;
    ext_host_sync(EXT_FN_VGA_MEM_WRITE,p,sizeof p,NULL,0);
    vga_mem_write(s,addr,value);
}
void ext_host_vga_mem_write16(VGAState *s,uint32_t addr,uint16_t value) {
    addr &= APERTURE-1u;
    if (addr>APERTURE-2u) {
        ext_host_vga_mem_write(s,addr,(uint8_t)value);
        ext_host_vga_mem_write(s,addr+1u,(uint8_t)(value>>8));
        return;
    }
    uint8_t p[5];ext_put24(p,addr);ext_put16(p+3,value);
    ext_host_sync(EXT_FN_VGA_MEM_WRITE16,p,sizeof p,NULL,0);
    vga_mem_write16(s,addr,value);
}
void ext_host_vga_mem_write32(VGAState *s,uint32_t addr,uint32_t value) {
    addr &= APERTURE-1u;
    if (addr>APERTURE-4u) {
        for (unsigned i=0;i<4;++i)
            ext_host_vga_mem_write(s,addr+i,(uint8_t)(value>>(8u*i)));
        return;
    }
    uint8_t p[7];ext_put24(p,addr);ext_put32(p+3,value);
    ext_host_sync(EXT_FN_VGA_MEM_WRITE32,p,sizeof p,NULL,0);
    vga_mem_write32(s,addr,value);
}
bool ext_host_vga_write_string(VGAState *s,uint32_t addr,uint8_t *buf,int len) {
    /* A false result is allowed only BEFORE any RPC. Use the existing
     * chain4 predicate, otherwise let the caller use scalar VGA semantics. */
    if (len<=0 || !buf || addr>=APERTURE || (unsigned)len>APERTURE-addr)
        return false;
    uint8_t *mirror=vga_chain4_write_span(s,addr,(uint32_t)len);
    if (!mirror) return false;
    uint8_t p[EXT_RPC_PAYLOAD];
    while (len) {
        unsigned n=(unsigned)len>WRITE_BYTES?WRITE_BYTES:(unsigned)len;
        ext_put24(p,addr);memcpy(p+3,buf,n);
        ext_host_sync(EXT_FN_VGA_MEM_WRITE,p,3+n,NULL,0);
        memcpy(mirror,p+3,n);
        addr+=n;buf+=n;mirror+=n;len-=(int)n;
    }
    return true;
}
static bool valid_span(uint32_t addr,size_t len) {
    return len && addr<APERTURE && len<=APERTURE-addr;
}

bool ext_host_vga_read_bytes(VGAState *s,uint32_t addr,uint8_t *buf,size_t len) {
    if (!buf || !valid_span(addr,len)) return false;
    while (len) {
        unsigned n=len>EXT_RPC_PAYLOAD?EXT_RPC_PAYLOAD:(unsigned)len;
        uint8_t p[4];ext_put24(p,addr);p[3]=(uint8_t)n;
        ext_host_sync(EXT_FN_VGA_MEM_READ,p,sizeof p,buf,n);
        for (unsigned i=0;i<n;++i) (void)vga_mem_read(s,addr+i);
        addr+=n;buf+=n;len-=n;
    }
    return true;
}

bool ext_host_vga_write_bytes(VGAState *s,uint32_t addr,const uint8_t *buf,size_t len) {
    if (!buf || !valid_span(addr,len)) return false;
    uint8_t p[EXT_RPC_PAYLOAD];
    while (len) {
        unsigned n=len>WRITE_BYTES?WRITE_BYTES:(unsigned)len;
        ext_put24(p,addr);memcpy(p+3,buf,n);
        ext_host_sync(EXT_FN_VGA_MEM_WRITE,p,n+3,NULL,0);
        for (unsigned i=0;i<n;++i) vga_mem_write(s,addr+i,p[3+i]);
        addr+=n;buf+=n;len-=n;
    }
    return true;
}

bool ext_host_vga_fill(VGAState *s,uint32_t addr,size_t len,uint8_t lo,uint8_t hi) {
    if (!valid_span(addr,len)) return false;
    uint8_t buf[WRITE_BYTES & ~1u];
    for (unsigned i=0;i<sizeof buf;++i) buf[i]=(i&1u)?hi:lo;
    while (len) {
        size_t n=len>sizeof buf?sizeof buf:len;
        ext_host_vga_write_bytes(s,addr,buf,n);
        addr+=(uint32_t)n;len-=n;
    }
    return true;
}

bool ext_host_vga_text_copy(VGAState *s,uint32_t dst,uint32_t src,size_t len) {
    /* Only odd/even text accesses: neither reads nor writes use latch.
     * A row copy is disjoint and wholly in the selected 32 KiB aperture.
     * Keep planar/latch-dependent operations on their original path. */
    unsigned map=(s->gr[6]>>2)&3u;
    uint32_t base=map==2?0x10000u:0x18000u;
    if (map<2 || (s->sr[4]&8u) || !(s->gr[5]&0x10u) ||
        !valid_span(src,len) || !valid_span(dst,len) ||
        src<base || dst<base || src+len>base+0x8000u || dst+len>base+0x8000u ||
        (src<dst+len && dst<src+len)) return false;
    uint8_t buf[WRITE_BYTES];
    while (len) {
        size_t n=len>sizeof buf?sizeof buf:len;
        ext_host_vga_read_bytes(s,src,buf,n);
        ext_host_vga_write_bytes(s,dst,buf,n);
        src+=(uint32_t)n;dst+=(uint32_t)n;len-=n;
    }
    return true;
}

void ext_host_vga_default_palette(VGAState *s,VGADefaultPalette palette) {
    /* Native INT 10h normally bypasses port I/O for this operation. Program
     * the same DAC values remotely, retaining the local mirror. Finish at
     * a known DAC write index on both adapters after a BIOS mode set. */
    vga_load_default_palette(s,palette);
    unsigned bytes=palette==VGA_DEFAULT_PALETTE_256?768u:192u;
    ext_host_vga_io_write(s,0x3c6,0xff);
    ext_host_vga_io_write(s,0x3c8,0);
    for (unsigned i=0;i<bytes;++i)
        ext_host_vga_io_write(s,0x3c9,s->palette[i]);
    ext_host_vga_io_write(s,0x3c8,0);
}
