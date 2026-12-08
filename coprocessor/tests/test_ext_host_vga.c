/* Native test of the HOST VGA adapter; local VGA and RPC are mocked. */
#include "ext_host_vga.h"
#include "ext_host_client.h"
#include "svga_rpc.h"
#include "svga_vram.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef EXT_TEST_THREADS
#include <pthread.h>
#endif
static uint8_t remote[0x20000], mirror[0x20000];
static uint8_t physical[SVGA_VRAM_BYTES];
static VGAState vga;
static unsigned calls, last_fn, last_len, local_reads, dac_bytes;
static bool fast, local_attr_data, remote_attr_data;
static unsigned remote_status_reads, queued_calls;
static uint32_t last_address, last_value;
void ext_host_check_context(void) {}
void ext_host_sync(uint8_t fn,const void *req,size_t len,void *reply,size_t reply_len) {
    const uint8_t *p=req;uint8_t *r=reply;
    ++calls;last_fn=fn;last_len=(unsigned)len;
    switch(fn) {
    case EXT_FN_VGA_IO_READ8:
        assert(len==1 && reply_len==1 && p[0]<EXT_VGA_PORT_COUNT);
        if(p[0]==0x3da-EXT_VGA_PORT_BASE || p[0]==0x3ba-EXT_VGA_PORT_BASE) {
            ++remote_status_reads;remote_attr_data=false;
        }
        r[0]=0x5a;break;
    case EXT_FN_VGA_IO_WRITE8:
        assert(len==2 && !reply_len && p[0]<EXT_VGA_PORT_COUNT);
        if(p[0]==0x3c0-EXT_VGA_PORT_BASE) remote_attr_data=!remote_attr_data;
        if(p[0]==0x3c9-EXT_VGA_PORT_BASE) assert(p[1]==vga.palette[dac_bytes++]);
        break;
    case EXT_FN_VBE_READ16:
        assert(len==1 && reply_len==2 && p[0]<=1);ext_put16(r,8);break;
    case EXT_FN_VBE_WRITE16:
        assert(len==3 && !reply_len && p[0]<=1);last_value=ext_get16(p+1);break;
    case EXT_FN_VRAM_RAW_READ:
        assert(len==4 && reply_len==p[3] && reply_len && reply_len<=EXT_RPC_PAYLOAD);
        last_address=ext_get24(p);
        assert(last_address<sizeof physical && reply_len<=sizeof physical-last_address);
        memcpy(r,physical+last_address,reply_len);break;
    case EXT_FN_VRAM_RAW_WRITE:
        assert(!reply_len && len>=4 && len<=EXT_RPC_PAYLOAD);
        last_address=ext_get24(p);
        assert(last_address<sizeof physical && len-3<=sizeof physical-last_address);
        memcpy(physical+last_address,p+3,len-3);break;
    case EXT_FN_VGA_MEM_READ:
        assert(len==4 && reply_len==p[3] && reply_len && reply_len<=EXT_RPC_PAYLOAD);
        last_address=ext_get24(p);
        assert(last_address<sizeof remote && reply_len<=sizeof remote-last_address);
        memcpy(r,remote+last_address,reply_len);break;
    case EXT_FN_VGA_MEM_WRITE:
    case EXT_FN_VGA_MEM_WRITE16:
    case EXT_FN_VGA_MEM_WRITE32:
        assert(!reply_len && len>=4 && len<=EXT_RPC_PAYLOAD);
        if(fn==EXT_FN_VGA_MEM_WRITE16) assert(len==5);
        if(fn==EXT_FN_VGA_MEM_WRITE32) assert(len==7);
        last_address=ext_get24(p);assert(last_address<sizeof remote && len-3<=sizeof remote-last_address);
        memcpy(remote+last_address,p+3,len-3);break;
    default: assert(!"unknown RPC");
    }
}
void ext_host_enqueue(uint8_t fn,const void *req,size_t len) {
    ++queued_calls;ext_host_sync(fn,req,len,NULL,0);
}
/* Simulated Core 1. An explicit producer barrier lets the worker run;
 * ordinary guest writes cannot call this packet assembly path. */
static uint32_t worker_now;
static bool worker_ready=true;
bool ext_host_background_ready(void) { return worker_ready; }
static bool pump_one(uint32_t now) {
    uint8_t fn,p[EXT_RPC_PAYLOAD];size_t len;
    if (!ext_host_vga_next(now,&fn,p,&len)) return false;
    ++queued_calls;ext_host_sync(fn,p,len,NULL,0);
    ext_host_vga_complete();return true;
}
static void pump(uint32_t now) {
    worker_now=now;
    while (pump_one(now)) {}
}
void ext_host_wait_background(void) {
    unsigned guard=0;
    while (ext_host_vga_pending()) {
        assert(++guard<10000);
        pump(worker_now);
    }
}
void vga_ioport_write(VGAState *s,uint32_t a,uint32_t v){
    if(a==0x3c0)local_attr_data=!local_attr_data;
    if(a==0x3b4 || a==0x3d4)s->cr_index=(uint8_t)v;
}
uint32_t vga_ioport_read(VGAState *s,uint32_t a){
    (void)s;++local_reads;
    if(a==0x3da || a==0x3ba){local_attr_data=false;return 0x09;}
    return 0;
}
void vbe_write(VGAState *s,uint32_t o,uint32_t v){if(!o)s->vbe_index=(uint16_t)v;}
uint32_t vbe_read(VGAState *s,uint32_t o){(void)o;return (unsigned)s->vga_ram_size>>16;}
void vga_mem_write(VGAState *s,uint32_t a,uint8_t v){(void)s;mirror[a]=v;}
uint8_t vga_mem_read(VGAState *s,uint32_t a){(void)s;++local_reads;return mirror[a];}
void vga_mem_write16(VGAState *s,uint32_t a,uint16_t v){(void)s;ext_put16(mirror+a,v);}
void vga_mem_write32(VGAState *s,uint32_t a,uint32_t v){(void)s;ext_put32(mirror+a,v);}
uint8_t *vga_chain4_write_span(VGAState *s,uint32_t a,uint32_t n){(void)s;return fast && a<65536 && n<=65536-a?mirror+a:NULL;}
void vga_load_default_palette(VGAState *s,VGADefaultPalette p){(void)p;for(unsigned i=0;i<768;++i)s->palette[i]=(uint8_t)(i%64);}
#ifdef EXT_TEST_THREADS
/* Optional native two-thread stress: build this test with -pthread and
 * -DEXT_TEST_THREADS. The producer and the consumer use the real adapter. */
static uint32_t worker_done;
static void *worker_thread(void *unused) {
    (void)unused;
    uint32_t now=100000u;
    while (!__atomic_load_n(&worker_done,__ATOMIC_ACQUIRE)) {
        pump(now);
        now+=1000u;
    }
    return NULL;
}
static void concurrent_text(void) {
    pthread_t worker;
    ext_host_vga_mem_write16(&vga,0x18000,0x1234);
    assert(pthread_create(&worker,NULL,worker_thread,NULL)==0);
    uint32_t state=0x12345678u;
    for (unsigned i=0;i<100000;++i) {
        state=state*1664525u+1013904223u;
        unsigned off=(state>>12)&4095u;
        ext_host_vga_mem_write(&vga,0x18000u+off,(uint8_t)state);
    }
    __atomic_store_n(&worker_done,1u,__ATOMIC_RELEASE);
    assert(pthread_join(worker,NULL)==0);
    ext_host_vga_flush();
    assert(!ext_host_vga_pending() && !memcmp(remote+0x18000,mirror+0x18000,4096));
    puts("EXT HOST VGA concurrent text: PASS (100000 stores)");
}
#endif
static void raw_transfers(void) {
    uint8_t a[513], b[513];
    for (unsigned i=0;i<sizeof a;++i) a[i]=(uint8_t)(i*37u);
    for (unsigned n=1;n<=sizeof a;++n) {
        unsigned off=SVGA_VRAM_BYTES-n;
        unsigned before=queued_calls;
        assert(ext_host_vram_write(off,a,n));
        const unsigned limit=((off|n)&3u)?125u:124u;
        assert(queued_calls-before==(n+limit-1u)/limit);
        assert(ext_host_vram_read(off,b,n));
        assert(!memcmp(a,b,n));
    }
    unsigned before=calls;
    assert(!ext_host_vram_write(SVGA_VRAM_BYTES-1,a,2));
    assert(!ext_host_vram_read(SVGA_VRAM_BYTES,b,1));
    assert(!ext_host_vram_write(0,NULL,1));
    assert(!ext_host_vram_read(0,b,0));
    assert(!ext_host_vram_write(1,a,SIZE_MAX));
    assert(calls==before);
    puts("EXT HOST raw VRAM: PASS (513 lengths)");
}
int main(void) {
    vga.vga_ram_size=256*1024;
    assert(ext_host_vga_io_read(&vga,0x3da)==0x09 && local_reads==1 && calls==0);
    ext_host_vga_io_write(&vga,0x3c4,2);assert(last_fn==EXT_FN_VGA_IO_WRITE8);
    ext_host_vbe_write(&vga,0,VBE_DISPI_INDEX_VIDEO_MEMORY_64K);
    assert(ext_host_vbe_read(&vga,1)==8); /* Remote capacity, not local mirror. */
    vga.vga_ram_size=512*1024;
    ext_host_vbe_write(&vga,0,VBE_DISPI_INDEX_BANK);
    for (unsigned bank=0;bank<8;++bank) {
        ext_host_vbe_write(&vga,1,bank);assert(last_value==bank);
    }
    ext_host_vbe_write(&vga,1,8);assert(last_value==0);
    ext_host_vbe_write(&vga,1,15);assert(last_value==7);
    ext_host_vbe_write(&vga,0,VBE_DISPI_INDEX_ENABLE);ext_host_vbe_write(&vga,1,0x41);assert(last_value==1);
    remote[0x18000]=0x42;assert(ext_host_vga_mem_read(&vga,0x18000)==0x42 && local_reads==2);
    vga.sr[4]=8; /* Wide chain4 outside the accepted span must stay wide. */
    ext_host_vga_mem_write16(&vga,0x18000,0x1234);assert(last_fn==EXT_FN_VGA_MEM_WRITE16);
    ext_host_vga_mem_write32(&vga,0x18002,0x89abcdef);assert(last_fn==EXT_FN_VGA_MEM_WRITE32);
    ext_host_vga_mem_write32(&vga,0x1fffe,0x44332211);ext_host_vga_flush();assert(remote[0x1fffe]==0x11 && remote[0x1ffff]==0x22 && remote[0]==0x33 && remote[1]==0x44);
    assert(!memcmp(remote,mirror,sizeof remote));
    uint8_t data[511];for(unsigned i=0;i<sizeof data;++i)data[i]=(uint8_t)(i*73u);
    unsigned old=calls;assert(!ext_host_vga_write_string(&vga,0,data,sizeof data) && calls==old);
    fast=true;
    for(unsigned n=1;n<=sizeof data;++n) {
        old=calls;assert(ext_host_vga_write_string(&vga,1024,data,(int)n));
        assert(calls-old==(n+124)/125 && !memcmp(remote+1024,data,n) && !memcmp(mirror+1024,data,n));
    }
    old=calls;assert(!ext_host_vga_write_string(&vga,65535,data,2) && calls==old);
    assert(!ext_host_vga_write_string(&vga,0x1ffff,data,2) && calls==old);
    assert(!ext_host_vga_write_string(&vga,0,data,-1) && calls==old);
    assert(!ext_host_vga_write_string(&vga,0,NULL,1) && calls==old);
    for(unsigned n=1;n<=sizeof data;++n) {
        old=calls;assert(ext_host_vga_write_bytes(&vga,0x18000,data,n));
        assert(calls-old==(n+124)/125);
        uint8_t out[511];old=calls;
        assert(ext_host_vga_read_bytes(&vga,0x18000,out,n));
        assert(calls-old==(n+127)/128 && !memcmp(out,data,n));
        assert(!memcmp(remote+0x18000,mirror+0x18000,n));
    }
    old=calls;assert(ext_host_vga_fill(&vga,0x18000,32768,' ',7));
    assert(calls-old==(32768+123)/124);
    for(unsigned i=0;i<32768;++i)assert(remote[0x18000+i]==((i&1)?7:' '));
    old=calls;assert(!ext_host_vga_fill(&vga,0x1ffff,2,0,0) && calls==old);
    assert(!ext_host_vga_read_bytes(&vga,0x1ffff,data,2) && calls==old);
    assert(!ext_host_vga_write_bytes(&vga,0x1ffff,data,2) && calls==old);
    assert(!ext_host_vga_text_copy(&vga,0x18000,0x18100,160) && calls==old);
    vga.sr[4]=0;vga.gr[6]=12;vga.gr[5]=0x10;
    assert(ext_host_vga_write_bytes(&vga,0x18100,data,160));
    old=calls;assert(ext_host_vga_text_copy(&vga,0x18000,0x18100,160));
    assert(calls-old==4 && !memcmp(remote+0x18000,data,160) && !memcmp(mirror+0x18000,data,160));
    old=calls;assert(!ext_host_vga_text_copy(&vga,0x18000,0x18002,160) && calls==old);
    vga.sr[4]=8;assert(!ext_host_vga_text_copy(&vga,0x18000,0x18100,160) && calls==old);
    /* Mixed contiguous scalar stores, barriers and exact ordering. */
    vga.sr[4]=0; fast=false;
    old=calls;
    for (unsigned i=0;i<2000;++i) ext_host_vga_mem_write16(&vga,0x18000+2*i,(uint16_t)(i^0x1234));
    ext_host_vga_flush();
    assert(calls-old==(2000+61)/62 && !memcmp(remote,mirror,sizeof remote));
    old=calls;
    ext_host_vga_mem_write(&vga,0x18000,0x12);
    ext_host_vga_mem_write16(&vga,0x18001,0x3456);
    ext_host_vga_mem_write32(&vga,0x18003,0x789abcde);
    assert(calls==old);
    assert(ext_host_vga_mem_read(&vga,0x18003)==0xde && calls==old+2);
    assert(!memcmp(remote,mirror,sizeof remote));
    old=calls;ext_host_vga_mem_write(&vga,0x18000,1);
    ext_host_vga_mem_write(&vga,0x18000,2);
    assert(calls==old+1 && remote[0x18000]==1);
    ext_host_vga_io_write(&vga,0x3c4,2);
    assert(calls==old+3 && remote[0x18000]==2);
    old=calls;ext_host_vga_mem_write(&vga,0x18010,3);
    ext_host_vbe_write(&vga,0,5);
    assert(calls==old+2 && remote[0x18010]==3);
    old=calls;ext_host_vga_mem_write(&vga,0x18020,4);
    ext_host_vga_write_bytes(&vga,0x18021,data,2);
    assert(calls==old+2 && remote[0x18020]==4);
    old=calls;ext_host_vga_mem_write(&vga,0x1ffff,0x55);
    ext_host_vga_mem_write(&vga,0,0xaa);ext_host_vga_flush();
    assert(calls==old+2 && remote[0x1ffff]==0x55 && remote[0]==0xaa);
    /* Chain4 all-plane span can be batched; other chain4 wide stays wide. */
    fast=true;vga.sr[4]=8;old=calls;
    ext_host_vga_mem_write32(&vga,1024,0x12345678);ext_host_vga_mem_write16(&vga,1028,0xabcd);
    assert(calls==old);ext_host_vga_flush();assert(calls==old+1 && last_fn==EXT_FN_VGA_MEM_WRITE);
    fast=false;old=calls;ext_host_vga_mem_write32(&vga,1024,0x11223344);
    assert(calls==old+1 && last_fn==EXT_FN_VGA_MEM_WRITE32);
    assert(!memcmp(remote,mirror,sizeof remote));
    ext_host_vga_default_palette(&vga,VGA_DEFAULT_PALETTE_EGA);assert(dac_bytes==192);
    dac_bytes=0;ext_host_vga_default_palette(&vga,VGA_DEFAULT_PALETTE_256);assert(dac_bytes==768);
    /* Status polling around every character must not split VRAM runs.
     * IN AX,DX also reads the unused neighboring byte. */
    vga.sr[4]=0;old=calls;
    for(unsigned i=0;i<2000;++i) {
        assert(ext_host_vga_io_read(&vga,0x3da)==9);
        assert(ext_host_vga_io_read(&vga,0x3db)==0);
        assert(ext_host_vga_io_read(&vga,0x3ba)==9);
        assert(ext_host_vga_io_read(&vga,0x3bb)==0);
        ext_host_vga_mem_write16(&vga,0x18000+2*i,(uint16_t)i);
    }
    ext_host_vga_flush();
    assert(calls-old==(2000+61)/62 && remote_status_reads==0);
    assert(!memcmp(remote,mirror,sizeof remote));
    /* First attribute access forwards exactly one deferred reset. */
    old=calls;remote_attr_data=true;
    ext_host_vga_io_write(&vga,0x3c0,0x12);
    assert(calls==old+2 && remote_status_reads==1);
    assert(remote_attr_data && local_attr_data);
    ext_host_vga_io_write(&vga,0x3c0,0x34);
    assert(calls==old+3 && !remote_attr_data && !local_attr_data);
    ext_host_vga_io_write(&vga,0x3c0,0x56);
    assert(remote_attr_data && local_attr_data);
    old=calls;
    for(unsigned i=0;i<10000;++i) assert(ext_host_vga_io_read(&vga,0x3da)==9);
    assert(calls==old && remote_attr_data && !local_attr_data);
    assert(ext_host_vga_io_read(&vga,0x3c0)==0x5a);
    assert(calls==old+2 && remote_status_reads==2 && !remote_attr_data);
    ext_host_vga_io_write(&vga,0x3c0,0x78);
    assert(calls==old+3 && local_attr_data && remote_attr_data);
    /* Cursor/DAC writes are deferred; critical CRTC page/memory mode
     * writes retain synchronous barriers. The mock counts both paths. */
    unsigned q=queued_calls;
    ext_host_vga_io_write(&vga,0x3d4,0x0e);
    ext_host_vga_io_write(&vga,0x3d5,0x12);
    ext_host_vga_io_write(&vga,0x3d4,0x0f);
    ext_host_vga_io_write(&vga,0x3d5,0x34);
    assert(queued_calls==q+4);
    ext_host_vga_io_write(&vga,0x3d4,0x0c);
    ext_host_vga_io_write(&vga,0x3d5,0x20);
    assert(queued_calls==q+5);
    ext_host_vga_io_write(&vga,0x3c4,4);
    ext_host_vga_io_write(&vga,0x3c5,8);
    assert(queued_calls==q+5);
    ext_host_vga_mem_write16(&vga,0x18000,0x1234);
    ext_host_vga_flush();
    assert(queued_calls==q+6);
    /* Text writes and complete BIOS cursor updates coalesce across
     * platform service boundaries. Other modes retain ordered runs. */
    vga.sr[4]=0;vga.sr[2]=3;vga.gr[4]=0;vga.gr[5]=0x10;vga.gr[6]=12;
    vga.msr=1;vga.vbe_regs[VBE_DISPI_INDEX_ENABLE]=0;
    old=calls;
    for (unsigned i=0;i<2000;++i) {
        ext_host_vga_mem_write16(&vga,0x18000+2*i,(uint16_t)(0x0700u|(i&255u)));
        assert(ext_host_vga_text_cursor(&vga,0x3d4,(uint16_t)i));
        pump(i*4u);
    }
    assert(calls==old);
    pump(16667u);
    assert(calls-old==32+4 && !memcmp(remote+0x18000,mirror+0x18000,4000));
    assert(vga.cr_index==0x0f);
    /* Sparse and repeated writes never overwrite unmodified gaps. */
    old=calls;remote[0x18001]=0x99;mirror[0x18001]=0x77;
    ext_host_vga_mem_write(&vga,0x18000,0x11);
    ext_host_vga_mem_write(&vga,0x18002,0x22);
    ext_host_vga_mem_write(&vga,0x18000,0x33);
    ext_host_vga_flush();
    assert(calls-old==2 && remote[0x18000]==0x33 && remote[0x18001]==0x99 && remote[0x18002]==0x22);
    /* A different text page and a critical register write force publication. */
    old=calls;ext_host_vga_mem_write(&vga,0x18010,0x45);
    ext_host_vga_mem_write(&vga,0x19010,0x56);
    assert(calls==old+1 && remote[0x18010]==0x45);
    ext_host_vga_io_write(&vga,0x3c4,4);
    assert(calls==old+3 && remote[0x19010]==0x56);
    /* Explicit reads publish pending changes first. */
    old=calls;ext_host_vga_mem_write(&vga,0x18000,0x87);
    assert(ext_host_vga_mem_read(&vga,0x18000)==0x87 && calls==old+2);
    /* Plane/latch-dependent writes must not use the text coalescer. */
    vga.gr[4]=2;old=calls;
    ext_host_vga_mem_write(&vga,0x18000,0x12);
    ext_host_vga_mem_write(&vga,0x18000,0x34);
    assert(calls==old+1);
    pump(20000u);
    assert(calls==old+2);
    assert(!ext_host_vga_text_cursor(&vga,0x3d4,123));
    /* Background work must not overtake an earlier FIFO run, and an
     * update racing an in-flight packet must survive to the next refresh. */
    vga.gr[4]=0;old=calls;
    ext_host_vga_mem_write16(&vga,0x18000,0x1234);
    worker_ready=false;pump(50000u);assert(calls==old && ext_host_vga_pending());
    worker_ready=true;
    uint8_t fn,packet[EXT_RPC_PAYLOAD];size_t len;
    assert(ext_host_vga_next(50000u,&fn,packet,&len));
    assert(fn==EXT_FN_VGA_MEM_WRITE && len==5 && ext_get16(packet+3)==0x1234);
    ext_host_vga_mem_write16(&vga,0x18000,0x5678);
    assert(ext_get16(packet+3)==0x1234 && ext_host_vga_pending());
    ext_host_sync(fn,packet,len,NULL,0);ext_host_vga_complete();
    pump(70000u);pump(70000u);
    assert(!ext_host_vga_pending() && ext_get16(remote+0x18000)==0x5678);
    /* A wide text store crossing bitmap words marks both words. */
    ext_host_vga_mem_write32(&vga,0x1801f,0x44332211);
    ext_host_vga_flush();
    assert(ext_get32(remote+0x1801f)==0x44332211 && !ext_host_vga_pending());
#ifdef EXT_TEST_THREADS
    concurrent_text();
#endif
    raw_transfers();
    puts("EXT HOST VGA adapter: PASS (Core 1 text/graphics publication and in-flight update)");
}
