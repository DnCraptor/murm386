#include "ext_host_vga.h"
#include "ext_host_client.h"
#include "svga_rpc.h"
#include "svga_vram.h"
#include <string.h>

#ifdef MURM_EXT_HOST
#define EXT_DATA(name) __attribute__((section(".bss.ext_host_sram." #name)))
#else
#define EXT_DATA(name)
#endif

enum { APERTURE=0x20000u, WRITE_BYTES=EXT_RPC_PAYLOAD-3 };

/* Core 0 stages stores and publishes work, never runs a periodic
 * sender. Only the open graphics run needs a short ownership lock;
 * text stores and complete cursor positions use atomic dirty flags. */
enum { TEXT_BYTES=4096, TEXT_PERIOD_US=16667, RUN_PERIOD_US=1000 };
static uint32_t run_lock, run_work, run_busy, force_publish;
static uint8_t pending[EXT_RPC_PAYLOAD] EXT_DATA(pending);
static unsigned pending_count;
static uint32_t pending_addr;
static uint32_t last_run_flush; /* Core 1 only */

static uint8_t text_data[TEXT_BYTES] EXT_DATA(text_data);
static uint32_t text_dirty[TEXT_BYTES/32] EXT_DATA(text_dirty);
static uint32_t text_base, text_work, text_busy, cursor_request;
/* Core 1 only: bounded forward scan, at most one page per refresh. */
static uint32_t last_text_flush, tx_cursor;
static unsigned text_scan, cursor_step;
static bool text_batch, active_run;

/* The register shadow (the local VGAState), published by Core 0 on its
 * register writes; Core 1 reads it only to restore a rebooted SLAVE. */
static VGAState *shadow;
static void note_shadow(VGAState *s) {
    __atomic_store_n(&shadow,s,__ATOMIC_RELEASE);
}

static bool try_run_lock(void) {
    uint32_t expected=0;
    return __atomic_compare_exchange_n(&run_lock,&expected,1u,false,
                                        __ATOMIC_ACQUIRE,__ATOMIC_RELAXED);
}
static void lock_run(void) {
    while (!try_run_lock()) { /* Core 1 copies at most one packet */ }
}
static void unlock_run(void) {
    __atomic_store_n(&run_lock,0u,__ATOMIC_RELEASE);
}

/* Full or disjoint graphics runs still enter the ordered SPSC FIFO from
 * its producer. No periodic work or clock reads on Core 0. */
static void flush_run_locked(void) {
    if (!pending_count) return;
    ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,pending,3+pending_count);
    pending_count=0;
    __atomic_store_n(&run_work,0u,__ATOMIC_RELEASE);
}
static void flush_run(void) {
    if (!__atomic_load_n(&run_work,__ATOMIC_ACQUIRE)) return;
    lock_run();flush_run_locked();unlock_run();
}

static bool plain_text(const VGAState *s) {
    unsigned map=(s->gr[6]>>2)&3u;
    return map>=2 && !(s->gr[6]&1u) && !(s->sr[4]&8u) &&
           (s->gr[5]&0x10u) && !(s->gr[4]&2u) && (s->sr[2]&3u)==3u &&
           !(s->vbe_regs[VBE_DISPI_INDEX_ENABLE]&VBE_DISPI_ENABLED);
}

static bool text_pending(void) {
    return __atomic_load_n(&text_work,__ATOMIC_ACQUIRE) ||
           __atomic_load_n(&text_busy,__ATOMIC_ACQUIRE);
}
bool ext_host_vga_pending(void) {
    /* Each busy flag is set before consuming the corresponding work flag
     * and cleared only after the last relevant ACK. */
    return __atomic_load_n(&run_work,__ATOMIC_ACQUIRE) ||
           __atomic_load_n(&run_busy,__ATOMIC_ACQUIRE) || text_pending();
}

void ext_host_vga_flush(void) {
    if (!ext_host_vga_pending()) return;
    ext_host_check_context();
    __atomic_store_n(&force_publish,1u,__ATOMIC_RELEASE);
    ext_host_wait_background();
    __atomic_store_n(&force_publish,0u,__ATOMIC_RELEASE);
}

/* An ordinary queued write must not overtake an earlier text/cursor
 * batch. Graphics runs already have FIFO order and need no ACK here. */
static void order_queued_write(void) {
    if (text_pending()) ext_host_vga_flush();
    else flush_run();
}

static bool dirty_byte(unsigned i) {
    return (__atomic_load_n(&text_dirty[i>>5],__ATOMIC_ACQUIRE)&
            (1u<<(i&31u)))!=0;
}
static unsigned next_dirty(unsigned i) {
    while (i<TEXT_BYTES) {
        uint32_t bits=__atomic_load_n(&text_dirty[i>>5],__ATOMIC_ACQUIRE);
        bits&=UINT32_MAX<<(i&31u);
        if (bits) return (i&~31u)+(unsigned)__builtin_ctz(bits);
        i=(i&~31u)+32u;
    }
    return TEXT_BYTES;
}

/* Clear only the selected bits, before copying data. A concurrent new
 * store either supplies the newer value to this packet or marks it for a
 * subsequent refresh. Never erase dirty bits after copying their data. */
static void take_text(uint8_t *dst,unsigned start,unsigned end) {
    while (start<end) {
        unsigned bit=start&31u, n=32u-bit;
        if (n>end-start) n=end-start;
        uint32_t mask=n==32u?UINT32_MAX:((1u<<n)-1u)<<bit;
        __atomic_fetch_and(&text_dirty[start>>5],~mask,__ATOMIC_ACQ_REL);
        for (unsigned i=0;i<n;++i)
            *dst++=__atomic_load_n(&text_data[start+i],__ATOMIC_RELAXED);
        start+=n;
    }
}

/* Core 1, only when earlier FIFO slots/mailbox have completed. Claim at
 * most one packet; no lock is held during RPC, including r22 recovery. */
bool ext_host_vga_next(uint32_t now,uint8_t *fn,uint8_t *p,size_t *len) {
    bool force=__atomic_load_n(&force_publish,__ATOMIC_ACQUIRE)!=0;
    if (__atomic_load_n(&run_work,__ATOMIC_ACQUIRE) &&
        (force || (uint32_t)(now-last_run_flush)>=RUN_PERIOD_US) && try_run_lock()) {
        /* A full run may have entered the FIFO before we got the lock. */
        if (pending_count && ext_host_background_ready()) {
            *fn=EXT_FN_VGA_MEM_WRITE;*len=3+pending_count;
            memcpy(p,pending,*len);pending_count=0;last_run_flush=now;
            active_run=true;
            __atomic_store_n(&run_busy,1u,__ATOMIC_RELEASE);
            __atomic_store_n(&run_work,0u,__ATOMIC_RELEASE);
            unlock_run();return true;
        }
        unlock_run();
    }
    if (!text_batch) {
        if (!__atomic_load_n(&text_work,__ATOMIC_ACQUIRE) ||
            (!force && (uint32_t)(now-last_text_flush)<TEXT_PERIOD_US)) return false;
        /* Read FIFO head after acquiring the producer's work publication. */
        if (!ext_host_background_ready()) return false;
        __atomic_store_n(&text_busy,1u,__ATOMIC_RELEASE);
        __atomic_exchange_n(&text_work,0u,__ATOMIC_ACQ_REL);
        text_batch=true;text_scan=0;last_text_flush=now;
    }
    if (text_scan<TEXT_BYTES) {
        unsigned start=next_dirty(text_scan);
        text_scan=start;
        if (start<TEXT_BYTES) {
            unsigned end=start+1u;
            while (end<TEXT_BYTES && end-start<WRITE_BYTES && dirty_byte(end)) ++end;
            ext_put24(p,__atomic_load_n(&text_base,__ATOMIC_RELAXED)+start);
            take_text(p+3,start,end);text_scan=end;
            *fn=EXT_FN_VGA_MEM_WRITE;*len=3+end-start;
            return true;
        }
    }
    if (!cursor_step) {
        tx_cursor=__atomic_exchange_n(&cursor_request,0u,__ATOMIC_ACQ_REL);
        if (tx_cursor) cursor_step=1;
    }
    if (cursor_step) {
        unsigned port=(tx_cursor&0x10000u)?0x3d4u:0x3b4u;
        p[0]=(uint8_t)(port-EXT_VGA_PORT_BASE+((cursor_step-1u)&1u));
        switch (cursor_step) {
        case 1:p[1]=0x0e;break;
        case 2:p[1]=(uint8_t)(tx_cursor>>8);break;
        case 3:p[1]=0x0f;break;
        default:p[1]=(uint8_t)tx_cursor;break;
        }
        *fn=EXT_FN_VGA_IO_WRITE8;*len=2;
        ++cursor_step;
        return true;
    }
    text_batch=false;
    __atomic_store_n(&text_busy,0u,__ATOMIC_RELEASE);
    return false;
}

void ext_host_vga_complete(void) {
    if (active_run) {
        active_run=false;
        __atomic_store_n(&run_busy,0u,__ATOMIC_RELEASE);
    } else if (cursor_step==5) {
        /* Stop after one complete cursor per refresh, not each new position. */
        cursor_step=0;text_batch=false;
        __atomic_store_n(&text_busy,0u,__ATOMIC_RELEASE);
    }
    /* After a text packet the next call continues scanning the page.
     * The final no-packet call clears text_busy. */
}

bool ext_host_vga_text_cursor(VGAState *s,uint16_t crtc,uint16_t pos) {
    if (!plain_text(s) || crtc!=((s->msr&1u)?0x3d4u:0x3b4u)) return false;
    ext_host_check_context();
    flush_run();
    vga_ioport_write(s,crtc,0x0e);
    vga_ioport_write(s,crtc+1u,pos>>8);
    vga_ioport_write(s,crtc,0x0f);
    vga_ioport_write(s,crtc+1u,pos&255u);
    uint32_t state=0x20000u|(crtc==0x3d4u?0x10000u:0u)|pos;
    __atomic_store_n(&cursor_request,state,__ATOMIC_RELEASE);
    __atomic_store_n(&text_work,1u,__ATOMIC_RELEASE);
    return true;
}

static bool stage_text(VGAState *s,uint32_t addr,uint32_t value,unsigned width) {
    if (!plain_text(s)) return false;
    uint32_t aperture_base=(s->gr[6]&12u)==8u?0x10000u:0x18000u;
    if (addr<aperture_base || addr-aperture_base>0x8000u-width) return false;
    uint32_t base=addr&~(uint32_t)(TEXT_BYTES-1u);
    unsigned off=(unsigned)(addr-base);
    if (width>TEXT_BYTES-off) return false;
    flush_run();
    if (__atomic_load_n(&text_base,__ATOMIC_RELAXED)!=base) {
        ext_host_vga_flush();
        __atomic_store_n(&text_base,base,__ATOMIC_RELAXED);
    }
    /* No sender lock, timer read, bitmap walk or packet assembly here. */
    for (unsigned i=0;i<width;++i)
        __atomic_store_n(&text_data[off+i],(uint8_t)(value>>(8u*i)),__ATOMIC_RELAXED);
    unsigned bit=off&31u, n=32u-bit;
    if (n>width) n=width;
    __atomic_fetch_or(&text_dirty[off>>5],((1u<<n)-1u)<<bit,__ATOMIC_RELEASE);
    if (n<width) __atomic_fetch_or(&text_dirty[(off+n)>>5],(1u<<(width-n))-1u,__ATOMIC_RELEASE);
    __atomic_store_n(&text_work,1u,__ATOMIC_RELEASE);
    return true;
}

static void append_bytes(VGAState *s,uint32_t addr,uint32_t value,unsigned width) {
    ext_host_check_context();
    if (stage_text(s,addr,value,width)) return;
    if (text_pending()) ext_host_vga_flush();
    lock_run();
    if (pending_count && (addr!=pending_addr+pending_count ||
                         width>WRITE_BYTES-pending_count))
        flush_run_locked();
    if (!pending_count) {
        pending_addr=addr;
        ext_put24(pending,addr);
    }
    for (unsigned i=0;i<width;++i)
        pending[3+pending_count++]=(uint8_t)(value>>(8u*i));
    if (pending_count==WRITE_BYTES) flush_run_locked();
    __atomic_store_n(&run_work,pending_count!=0,__ATOMIC_RELEASE);
    unlock_run();
}

/* Non-chain4 wide writes already decompose into ordered byte writes.
 * In chain4 the existing wide helpers test only the first plane, so
 * use byte semantics only for an all-planes contiguous bank-zero span. */
static bool can_append_wide(VGAState *s,uint32_t addr,unsigned width) {
#ifdef MURM_EXT_HOST
    return !(s->sr[4]&8u) || vga_host_chain4_span(s,addr,width);
#else
    return !(s->sr[4]&8u) || vga_chain4_write_span(s,addr,width)!=NULL;
#endif
}

/* Input Status 1 follows the HOST scanline timing. Its only VGA register
 * side effect is resetting the attribute controller address/data phase.
 * Defer that idempotent reset on SLAVE until the next access to 3C0h.
 * Polling must neither wait for EXT nor split a contiguous VRAM run. */
static bool attr_reset_pending;

static void sync_attr_phase(uint32_t addr) {
    if (addr==0x3c0 && attr_reset_pending) {
        uint8_t p=0x3da-EXT_VGA_PORT_BASE, ignored;
        ext_host_sync(EXT_FN_VGA_IO_READ8,&p,1,&ignored,1);
        attr_reset_pending=false;
    }
}

/* Other guest reads still use SLAVE until the register mirror has been
 * audited. In AX,DX at 3BAh/3DAh also reads the adjacent unused port. */
uint32_t ext_host_vga_io_read(VGAState *s,uint32_t addr) {
    if (addr==0x3ba || addr==0x3da) {
        ext_host_check_context();
        attr_reset_pending=true;
        return vga_ioport_read(s,addr);
    }
    if (addr==0x3bb || addr==0x3db)
        return vga_ioport_read(s,addr);
    ext_host_vga_flush();
    sync_attr_phase(addr);
    if (addr<EXT_VGA_PORT_BASE || addr>=EXT_VGA_PORT_BASE+EXT_VGA_PORT_COUNT)
        return vga_ioport_read(s,addr);
    uint8_t p=(uint8_t)(addr-EXT_VGA_PORT_BASE),r;
    ext_host_sync(EXT_FN_VGA_IO_READ8,&p,1,&r,1);
    (void)vga_ioport_read(s,addr);
    return r;
}
/* Cursor and DAC writes only affect presentation. They may be delayed,
 * but must retain FIFO order (DAC and CRTC use indexed state). CRTC
 * index writes can also queue; a following critical data write drains
 * them. Page flips, addressing/memory modes and all reads are barriers. */
static bool deferred_io(const VGAState *s,uint32_t addr) {
    switch (addr) {
    case 0x3b4: case 0x3d4:
    case 0x3c6: case 0x3c7: case 0x3c8: case 0x3c9:
        return true;
    case 0x3b5: case 0x3d5:
        return s->cr_index==0x0a || s->cr_index==0x0b ||
               s->cr_index==0x0e || s->cr_index==0x0f;
    default:
        return false;
    }
}

void ext_host_vga_io_write(VGAState *s,uint32_t addr,uint32_t value) {
    note_shadow(s);
    const bool deferred=deferred_io(s,addr);
    if (deferred) order_queued_write();
    else ext_host_vga_flush();
    sync_attr_phase(addr);
    if (addr>=EXT_VGA_PORT_BASE && addr<EXT_VGA_PORT_BASE+EXT_VGA_PORT_COUNT) {
        uint8_t p[2]={(uint8_t)(addr-EXT_VGA_PORT_BASE),(uint8_t)value};
        if (deferred) ext_host_enqueue(EXT_FN_VGA_IO_WRITE8,p,sizeof p);
        else ext_host_sync(EXT_FN_VGA_IO_WRITE8,p,sizeof p,NULL,0);
    }
    vga_ioport_write(s,addr,value);
}
uint32_t ext_host_vbe_read(VGAState *s,uint32_t offset) {
    ext_host_vga_flush();
    uint8_t p=(uint8_t)offset,r[2];
    ext_host_sync(EXT_FN_VBE_READ16,&p,1,r,sizeof r);
    /* The remote DISPI adapter owns the guest-visible VRAM capacity. */
    (void)s;
    return ext_get16(r);
}
void ext_host_vbe_write(VGAState *s,uint32_t offset,uint32_t value) {
    note_shadow(s);
    ext_host_vga_flush();
    if (offset==1 && s->vbe_index==VBE_DISPI_INDEX_BANK)
        value &= ((unsigned)s->vga_ram_size>>16)-1u;
    if (offset==1 && s->vbe_index==VBE_DISPI_INDEX_ENABLE)
        value &= ~VBE_DISPI_LFB_ENABLED;
    uint8_t p[3]={(uint8_t)offset};
    ext_put16(p+1,(uint16_t)value);
    ext_host_sync(EXT_FN_VBE_WRITE16,p,sizeof p,NULL,0);
    vbe_write(s,offset,value);
}

uint8_t ext_host_vga_mem_read(VGAState *s,uint32_t addr) {
    ext_host_vga_flush();
    uint8_t p[4],r;
    addr &= APERTURE-1u;
    ext_put24(p,addr); p[3]=1;
    ext_host_sync(EXT_FN_VGA_MEM_READ,p,sizeof p,&r,1);
    (void)vga_mem_read(s,addr);
    return r;
}
void ext_host_vga_mem_write(VGAState *s,uint32_t addr,uint8_t value) {
    addr &= APERTURE-1u;
    append_bytes(s,addr,value,1);
    vga_mem_write(s,addr,value);
}
void ext_host_vga_mem_write16(VGAState *s,uint32_t addr,uint16_t value) {
    addr &= APERTURE-1u;
    if (addr>APERTURE-2u) {
        ext_host_vga_mem_write(s,addr,(uint8_t)value);
        ext_host_vga_mem_write(s,addr+1u,(uint8_t)(value>>8));
        return;
    }
    if (can_append_wide(s,addr,2)) {
        append_bytes(s,addr,value,2);
        vga_mem_write16(s,addr,value);
        return;
    }
    order_queued_write();
    uint8_t p[5];ext_put24(p,addr);ext_put16(p+3,value);
    ext_host_enqueue(EXT_FN_VGA_MEM_WRITE16,p,sizeof p);
    vga_mem_write16(s,addr,value);
}
void ext_host_vga_mem_write32(VGAState *s,uint32_t addr,uint32_t value) {
    addr &= APERTURE-1u;
    if (addr>APERTURE-4u) {
        for (unsigned i=0;i<4;++i)
            ext_host_vga_mem_write(s,addr+i,(uint8_t)(value>>(8u*i)));
        return;
    }
    if (can_append_wide(s,addr,4)) {
        append_bytes(s,addr,value,4);
        vga_mem_write32(s,addr,value);
        return;
    }
    order_queued_write();
    uint8_t p[7];ext_put24(p,addr);ext_put32(p+3,value);
    ext_host_enqueue(EXT_FN_VGA_MEM_WRITE32,p,sizeof p);
    vga_mem_write32(s,addr,value);
}
bool ext_host_vga_write_string(VGAState *s,uint32_t addr,uint8_t *buf,int len) {
    /* A false result is allowed only BEFORE any RPC. Use the existing
     * chain4 predicate, otherwise let the caller use scalar VGA semantics. */
    if (len<=0 || !buf || addr>=APERTURE || (unsigned)len>APERTURE-addr)
        return false;
#ifdef MURM_EXT_HOST
    if (!vga_host_chain4_span(s,addr,(uint32_t)len)) return false;
#else
    uint8_t *mirror=vga_chain4_write_span(s,addr,(uint32_t)len);
    if (!mirror) return false;
#endif
    order_queued_write();
    uint8_t p[EXT_RPC_PAYLOAD];
    while (len) {
        unsigned n=(unsigned)len>WRITE_BYTES?WRITE_BYTES:(unsigned)len;
        ext_put24(p,addr);memcpy(p+3,buf,n);
        ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,p,3+n);
#ifndef MURM_EXT_HOST
        memcpy(mirror,p+3,n);mirror+=n;
#endif
        addr+=n;buf+=n;len-=(int)n;
    }
    return true;
}
static bool valid_span(uint32_t addr,size_t len) {
    return len && addr<APERTURE && len<=APERTURE-addr;
}
#ifdef MURM_EXT_HOST
static inline bool local_text_access(const VGAState *s) {
    return !(s->gr[6]&1u) && !(s->sr[4]&8u) &&
           !(s->vbe_regs[VBE_DISPI_INDEX_ENABLE]&VBE_DISPI_ENABLED);
}
#endif

bool ext_host_vga_read_bytes(VGAState *s,uint32_t addr,uint8_t *buf,size_t len) {
    if (!buf || !valid_span(addr,len)) return false;
    ext_host_vga_flush();
    while (len) {
        unsigned n=len>EXT_RPC_PAYLOAD?EXT_RPC_PAYLOAD:(unsigned)len;
        uint8_t p[4];ext_put24(p,addr);p[3]=(uint8_t)n;
        ext_host_sync(EXT_FN_VGA_MEM_READ,p,sizeof p,buf,n);
#ifdef MURM_EXT_HOST
        if (local_text_access(s))
#endif
        for (unsigned i=0;i<n;++i) (void)vga_mem_read(s,addr+i);
        addr+=n;buf+=n;len-=n;
    }
    return true;
}

bool ext_host_vga_write_bytes(VGAState *s,uint32_t addr,const uint8_t *buf,size_t len) {
    if (!buf || !valid_span(addr,len)) return false;
    order_queued_write();
    uint8_t p[EXT_RPC_PAYLOAD];
    while (len) {
        unsigned n=len>WRITE_BYTES?WRITE_BYTES:(unsigned)len;
        ext_put24(p,addr);memcpy(p+3,buf,n);
        ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,p,n+3);
#ifdef MURM_EXT_HOST
        if (local_text_access(s))
#endif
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

static bool raw_span(uint32_t addr,size_t len) {
    return len && addr<SVGA_VRAM_BYTES && len<=SVGA_VRAM_BYTES-addr;
}
bool ext_host_vram_read(uint32_t addr,void *buf,size_t len) {
    if (!buf || !raw_span(addr,len)) return false;
    ext_host_vga_flush();
    uint8_t *dst=buf;
    while (len) {
        unsigned n=len>EXT_RPC_PAYLOAD?EXT_RPC_PAYLOAD:(unsigned)len;
        uint8_t p[4]; ext_put24(p,addr); p[3]=(uint8_t)n;
        ext_host_sync(EXT_FN_VRAM_RAW_READ,p,sizeof p,dst,n);
        addr+=n;dst+=n;len-=n;
    }
    return true;
}
bool ext_host_vram_write(uint32_t addr,const void *buf,size_t len) {
    if (!buf || !raw_span(addr,len)) return false;
    order_queued_write();
    const uint8_t *src=buf;
    uint8_t p[EXT_RPC_PAYLOAD];
    /* For planar callers keep complete 4-byte plane words in each packet. */
    const unsigned limit=((addr|len)&3u)?WRITE_BYTES:(WRITE_BYTES&~3u);
    while (len) {
        unsigned n=len>limit?limit:(unsigned)len;
        ext_put24(p,addr);memcpy(p+3,src,n);
        ext_host_enqueue(EXT_FN_VRAM_RAW_WRITE,p,n+3);
        addr+=n;src+=n;len-=n;
    }
    return true;
}

void ext_host_vga_default_palette(VGAState *s,VGADefaultPalette palette) {
    ext_host_vga_flush();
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

/* Each call walks the sequence from the start to operation i: about a
 * thousand short steps, once per SLAVE reboot. The order is one a freshly
 * booted SLAVE accepts: misc, sequencer, CRTC (unlocked first), graphics,
 * attribute (flip-flop reset by a status read), DAC, the index registers,
 * DISPI last. */
#define RESTORE_IO(port,val) do { if (!i--) { *fn=EXT_FN_VGA_IO_WRITE8; \
    p[0]=(uint8_t)((port)-EXT_VGA_PORT_BASE); p[1]=(uint8_t)(val); \
    *len=2; return true; } } while (0)
#define RESTORE_READ(port) do { if (!i--) { *fn=EXT_FN_VGA_IO_READ8; \
    p[0]=(uint8_t)((port)-EXT_VGA_PORT_BASE); *len=1; return true; } } while (0)
#define RESTORE_VBE(offset,val) do { if (!i--) { *fn=EXT_FN_VBE_WRITE16; \
    p[0]=(uint8_t)(offset); ext_put16(p+1,(uint16_t)(val)); \
    *len=3; return true; } } while (0)
bool ext_host_vga_restore_step(unsigned i,uint8_t *fn,uint8_t *p,size_t *len) {
    const VGAState *s=__atomic_load_n(&shadow,__ATOMIC_ACQUIRE);
    if (!s) return false;
    const unsigned crtc=(s->msr&1u) ? 0x3d4u : 0x3b4u;
    RESTORE_IO(0x3c2,s->msr);
    for (unsigned r=0;r<8;++r) { RESTORE_IO(0x3c4,r); RESTORE_IO(0x3c5,s->sr[r]); }
    RESTORE_IO(crtc,0x11); RESTORE_IO(crtc+1,s->cr[0x11]&0x7fu);
    for (unsigned r=0;r<=0x18;++r) {
        if (r==0x11) continue;
        RESTORE_IO(crtc,r); RESTORE_IO(crtc+1,s->cr[r]);
    }
    RESTORE_IO(crtc,0x11); RESTORE_IO(crtc+1,s->cr[0x11]);
    for (unsigned r=0;r<9;++r) { RESTORE_IO(0x3ce,r); RESTORE_IO(0x3cf,s->gr[r]); }
    RESTORE_READ(crtc+6);
    for (unsigned r=0;r<21;++r) { RESTORE_IO(0x3c0,r); RESTORE_IO(0x3c0,s->ar[r]); }
    RESTORE_IO(0x3c0,s->ar_index);
    if (!s->ar_flip_flop) RESTORE_READ(crtc+6);
    RESTORE_IO(0x3c6,s->pel_mask);
    RESTORE_IO(0x3c8,0);
    for (unsigned k=0;k<768;++k) RESTORE_IO(0x3c9,s->palette[k]);
    if (s->dac_state==3) {
        RESTORE_IO(0x3c7,s->dac_read_index);
        for (unsigned k=0;k<s->dac_sub_index;++k) RESTORE_READ(0x3c9);
    } else {
        RESTORE_IO(0x3c8,s->dac_write_index);
        for (unsigned k=0;k<s->dac_sub_index && k<3u;++k) RESTORE_IO(0x3c9,s->dac_cache[k]);
    }
    RESTORE_IO(0x3c4,s->sr_index);
    RESTORE_IO(crtc,s->cr_index);
    RESTORE_IO(0x3ce,s->gr_index);
    if (s->vbe_regs[VBE_DISPI_INDEX_ENABLE]&VBE_DISPI_ENABLED) {
        static const uint8_t regs[]={VBE_DISPI_INDEX_XRES,VBE_DISPI_INDEX_YRES,
            VBE_DISPI_INDEX_BPP,VBE_DISPI_INDEX_VIRT_WIDTH,VBE_DISPI_INDEX_X_OFFSET,
            VBE_DISPI_INDEX_Y_OFFSET,VBE_DISPI_INDEX_BANK};
        for (unsigned r=0;r<sizeof regs;++r) {
            RESTORE_VBE(0,regs[r]); RESTORE_VBE(1,s->vbe_regs[regs[r]]);
        }
        RESTORE_VBE(0,VBE_DISPI_INDEX_ENABLE);
        RESTORE_VBE(1,(s->vbe_regs[VBE_DISPI_INDEX_ENABLE]|VBE_DISPI_NOCLEARMEM)&
                      ~VBE_DISPI_LFB_ENABLED);
    }
    RESTORE_VBE(0,s->vbe_index);
    return false;
}
