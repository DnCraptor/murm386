/* Native test: compile with -Icoprocessor/tests/mock_ext_host -Icoprocessor
 * and link ext_host_client.c. The wire and hardware are mocked; this tests
 * the client state machine, not the already-tested r21 physical transport. */
#include "ext_host_client.h"
#include "ext_discovery.h"
#include "svga_rpc.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>

static uint32_t now=0xfffff000u, clock_hz=378000000u;
static unsigned init_count, trials, last_offered, last_return, last_probe;
static unsigned led, echoes, writes, idles;
static bool peer, fail_echo, fail_write, wrong_info, wrong_revision;
static uint32_t baud;
static jmp_buf fail_stop;
static bool trap_expected;
unsigned get_core_num(void) { return 0; }
void tight_loop_contents(void) { ++now; ext_host_poll(); }
_Noreturn void panic(const char *fmt, ...) {
    assert(trap_expected && fmt);
    longjmp(fail_stop,1);
}
uint32_t time_us_32(void) { return now; }
uint32_t clock_get_hz(int clock) { (void)clock; return clock_hz; }
bool ext_sio_init(void) { ++init_count; return true; }
void ext_sio_idle(void) { ++idles; }
void ext_sio_led(unsigned c) { led=c; }
bool ext_sio_discover_host(unsigned offered,unsigned probe_mask,unsigned return_limit,ext_link_config *cfg) {
    ++trials; last_offered=offered; last_return=return_limit; last_probe=probe_mask;
    if (!peer) return false;
    *cfg=(ext_link_config){0};
    for (unsigned i=0;i<3;++i) if (offered & (1u<<i)) cfg->masks[i]=probe_mask;
    cfg->baud=baud=ext_discovery_baud(ext_discovery_best(cfg->masks));
    cfg->mask=(uint8_t)probe_mask; cfg->return_mask=(uint8_t)return_limit;
    return true;
}
bool ext_sio_send(void *ctx,uint8_t v) { (void)ctx;(void)v;return true; }
bool ext_sio_receive(void *ctx,uint8_t *v) { (void)ctx;(void)v;return true; }
bool ext_sio_send16(void *ctx,uint16_t v) { (void)ctx;(void)v;return true; }
bool ext_sio_receive16(void *ctx,uint16_t *v) { (void)ctx;(void)v;return true; }
bool ext_sio_finish_tx(void *ctx) { (void)ctx;return true; }
bool ext_sio_finish_rx(void *ctx) { (void)ctx;return true; }
bool ext_sio_send_block_crc(void *ctx,const uint8_t *p,size_t n,uint16_t *crc) {
    (void)ctx;(void)p;(void)n;(void)crc;return true;
}
bool ext_sio_receive_block(void *ctx,uint8_t *p,size_t n) { (void)ctx;(void)p;(void)n;return true; }
bool ext_wire_hello(const ext_wire_io *io,void *bus) { assert(io && !bus);return peer; }
bool ext_wire_host(const ext_wire_io *io,void *bus,ext_wire_buffers *b,size_t n,size_t *reply_len) {
    assert(io && !bus && n==(size_t)EXT_RPC_HEADER+b->request[1]);
    assert(b->request[3]==EXT_RPC_EXPECT);
    uint8_t *r=b->reply+EXT_RPC_HEADER;
    const uint8_t fn=b->request[0];
    unsigned len=0;
    if (fn==EXT_WIRE_TEST_BUILD) {
        len=EXT_LINK_BUILD_BYTES;
        memset(r,0,len);
        ext_put16(r,wrong_revision ? EXT_LINK_REVISION+1u : EXT_LINK_REVISION);
    } else if (fn==EXT_WIRE_TEST_ECHO) {
        ++echoes;
        if (fail_echo || !peer) return false;
        len=EXT_RPC_PAYLOAD;
        assert(n==EXT_RPC_FRAME);
        memcpy(r,b->request+EXT_RPC_HEADER,len);
        /* Corrupt a CRC-valid echo to exercise the client comparison. */
        if (baud==60000000u) r[7]^=4;
    } else if (fn==EXT_FN_GET_INFO) {
        len=7; r[0]=EXT_RPC_VERSION; r[1]=EXT_RPC_PAYLOAD;
        ext_put16(r+2,wrong_info?256:512);ext_put16(r+4,501);r[6]=EXT_CAP_SVGA;
    } else {
        assert(fn==EXT_FN_VGA_MEM_WRITE);
        assert(n==EXT_RPC_HEADER+4);
        ++writes;
        if (fail_write) return false; /* execution happened, ACK lost */
    }
    ext_rpc_header(b->reply,fn,(uint8_t)len,b->request[2],EXT_RPC_RESPONSE,0);
    *reply_len=EXT_RPC_HEADER+len;
    return true;
}
static void poll_after(uint32_t us) { now+=us;ext_host_poll(); }
int main(void) {
    ext_host_info info;
    ext_host_poll();assert(!init_count && led==4);
    clock_hz=504000000u;
    ext_host_poll();assert(init_count==1 && trials==1 && last_offered==7 && last_return==15);
    poll_after(7999);assert(trials==1);
    peer=true;
    poll_after(1);assert(trials==2 && last_offered==7 && last_return==15 && !ext_host_get_info(&info));
    poll_after(8000);assert(trials==3 && last_offered==7 && last_return==1 && !ext_host_get_info(&info));
    poll_after(8000);assert(trials==4 && last_offered==6 && last_return==15);
    assert(ext_host_get_info(&info) && info.link.baud==48000000u && info.vram_kib==512 && info.sram_kib==501);
    assert(led==0 && echoes==69 && writes==0);
    unsigned old_echo=echoes;
    poll_after(19999);assert(echoes==old_echo);
    poll_after(1);assert(echoes==old_echo+1);
    uint8_t request[]={0,0,0,42};
    assert(!ext_host_call(EXT_FN_VGA_MEM_WRITE,NULL,4,NULL,0));assert(writes==0);
    assert(ext_host_call(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0));assert(writes==1);
    fail_write=true;
    assert(!ext_host_call(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0));assert(writes==2);
    assert(!ext_host_get_info(&info));
    assert(!ext_host_call(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0));assert(writes==2);
    fail_write=false;
    poll_after(8000);assert(last_offered==2 && last_return==15 && last_probe==15);
    assert(ext_host_get_info(&info) && writes==2);
    fail_echo=true;
    poll_after(20000);assert(!ext_host_get_info(&info));
    fail_echo=false;peer=false;
    poll_after(8000);assert(last_offered==2);
    poll_after(200000);assert(last_offered==7 && last_return==15 && writes==2);
    peer=true;wrong_revision=true;
    poll_after(8000);assert(!ext_host_get_info(&info));
    wrong_revision=false;
    poll_after(8000);assert(!ext_host_get_info(&info));
    wrong_info=true;
    poll_after(8000);assert(!ext_host_get_info(&info));
    wrong_info=false;
    poll_after(8000);assert(ext_host_get_info(&info) && info.link.baud==48000000u);
    assert(init_count==1 && writes==2 && idles>0);
    /* Core 0 synchronous mailbox. A lost ACK is terminal for the guest,
     * even if the link subsequently reconnects. */
    ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
    assert(writes==3);
    fail_write=true;
    trap_expected=true;
    if (!setjmp(fail_stop)) {
        ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
        assert(!"expected fail-stop");
    }
    assert(writes==4);
    fail_write=false;
    poll_after(8000);
    assert(ext_host_get_info(&info) && writes==4);
    if (!setjmp(fail_stop)) {
        ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
        assert(!"expected fail-stop after recovery");
    }
    assert(writes==4);
    puts("EXT host client: PASS");
}
