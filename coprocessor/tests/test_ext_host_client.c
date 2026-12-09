/* Native test: compile with -Icoprocessor/tests/mock_ext_host -Icoprocessor
 * and link ext_host_client.c. The wire and hardware are mocked; this tests
 * the client state machine, not the already-tested r21 physical transport. */
#include "ext_host_client.h"
#include "ext_forward_link.h"
#include "svga_rpc.h"
#include "ext_session.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>

static uint32_t now=0xfffff000u, clock_hz=378000000u;
static unsigned init_count, trials, last_offered, last_return, last_probe, last_phase;
static unsigned led, echoes, writes, idles;
static bool peer, fail_echo, wrong_info, wrong_revision;
static bool fail_before, fail_after, fail_result, fail_query, reset_on_loss;
static unsigned wire_error, reads, queries, results, begins;
static uint8_t write_values[4096];
static ext_session slave;
static uint32_t baud;
static jmp_buf fail_stop;
static bool trap_expected, freeze_worker;
static unsigned mock_core;
static unsigned fault_reason, fault_wire, fault_fn;
static bool bg_pending,bg_inflight;
static uint8_t bg_value;
bool ext_host_vga_pending(void) { return bg_pending || bg_inflight; }
bool ext_host_vga_next(uint32_t t,uint8_t *fn,uint8_t *data,size_t *len) {
    (void)t;
    if (!bg_pending || !ext_host_background_ready()) return false;
    *fn=EXT_FN_VGA_MEM_WRITE;*len=4;memset(data,0,3);data[3]=bg_value;
    bg_inflight=true;bg_pending=false;return true;
}
void ext_host_vga_complete(void) { assert(bg_inflight);bg_inflight=false; }
/* A rebooted SLAVE gets two register writes and a status read. */
static unsigned restore_ops, waiting_on, waiting_off;
bool ext_host_vga_restore_step(unsigned i,uint8_t *fn,uint8_t *data,size_t *len) {
    if (i>=3) return false;
    *fn=i==2 ? EXT_FN_VGA_IO_READ8 : EXT_FN_VGA_IO_WRITE8;
    data[0]=(uint8_t)(0x14+i);data[1]=(uint8_t)i;*len=i==2 ? 1 : 2;
    return true;
}
void ext_host_link_waiting(bool waiting) {
    if (!waiting) { ++waiting_off; return; }
    ++waiting_on;
    if (freeze_worker) longjmp(fail_stop,2);
}
void ext_host_vga_flush(void) { ext_host_wait_background(); }
void ext_host_guest_fault(uint8_t fn,unsigned reason,unsigned wire_error) {
    assert(trap_expected);
    fault_fn=fn;fault_reason=reason;fault_wire=wire_error;
    longjmp(fail_stop,1);
}
unsigned ext_wire_host_error(void) { return wire_error; }
unsigned get_core_num(void) { return mock_core; }
void tight_loop_contents(void) {
    if (freeze_worker) now+=1000000u;
    else { now+=100; ext_host_poll(); }
}
_Noreturn void panic(const char *fmt, ...) {
    assert(trap_expected && fmt);
    longjmp(fail_stop,1);
}
uint32_t time_us_32(void) { return now; }
uint32_t clock_get_hz(int clock) { (void)clock; return clock_hz; }
bool ext_sio_init(void) { ++init_count; return true; }
void ext_sio_idle(void) { ++idles; }
void ext_sio_led(unsigned c) { led=c; }
bool ext_sio_discover_host(unsigned offered,unsigned probe_mask,unsigned return_limit,
        const uint8_t phases[3],ext_link_config *cfg) {
    ++trials; last_offered=offered; last_return=return_limit; last_probe=probe_mask;
    if (!peer) return false;
    *cfg=(ext_link_config){0};
    for (unsigned i=0;i<3;++i) if (offered & (1u<<i)) cfg->masks[i]=probe_mask;
    unsigned selected=ext_fwd_best(cfg->masks);
    cfg->baud=baud=ext_discovery_baud(selected);
    cfg->phase=last_phase=phases[selected];
    cfg->mask=(ext_fwd_mask_t)probe_mask; cfg->return_mask=(uint8_t)return_limit;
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
    wire_error=0;
    if (ext_session_control_fn(fn)) {
        if (fn==EXT_WIRE_SESSION_QUERY) { ++queries; if(fail_query) {fail_query=false;wire_error=6;return false;} }
        if (fn==EXT_WIRE_SESSION_RESULT) { ++results; if(fail_result) {fail_result=false;wire_error=6;return false;} }
        if (fn==EXT_WIRE_SESSION_BEGIN) ++begins;
        assert(ext_session_control(&slave,b->request,n,b->reply,sizeof b->reply,reply_len)==EXT_RPC_OK);
        return true;
    }
    if (fn==EXT_WIRE_TEST_BUILD) {
        len=EXT_LINK_BUILD_BYTES;
        memset(r,0,len);
        ext_put16(r,wrong_revision ? EXT_LINK_REVISION+1u : EXT_LINK_REVISION);
    } else if (fn==EXT_WIRE_TEST_ECHO) {
        ++echoes;
        if (fail_echo || !peer) { wire_error=6;return false; }
        len=EXT_RPC_PAYLOAD;
        assert(n==EXT_RPC_FRAME);
        memcpy(r,b->request+EXT_RPC_HEADER,len);
        /* Corrupt a CRC-valid echo to exercise the client comparison. */
        if (baud==60000000u) r[7]^=4;
    } else if (fn==EXT_FN_GET_INFO) {
        len=7; r[0]=EXT_RPC_VERSION; r[1]=EXT_RPC_PAYLOAD;
        ext_put16(r+2,wrong_info?256:512);ext_put16(r+4,501);r[6]=EXT_CAP_SVGA|EXT_CAP_800X600;
    } else {
        assert(ext_session_accept(&slave,b->request,n));
        if (fail_before) { fail_before=false;wire_error=6;return false; }
        if (fn==EXT_FN_VGA_IO_WRITE8 || fn==EXT_FN_VGA_IO_READ8) {
            assert(b->request[EXT_RPC_HEADER]==0x14+restore_ops%3u);
            len=fn==EXT_FN_VGA_IO_READ8;r[0]=0;++restore_ops;
        } else if (fn==EXT_FN_VGA_MEM_WRITE) {
            assert(n==EXT_RPC_HEADER+4 && writes<sizeof write_values);
            write_values[writes++]=b->request[EXT_RPC_HEADER+3];
        } else {
            assert(fn==EXT_FN_VGA_MEM_READ);++reads;len=EXT_RPC_PAYLOAD;
            for (unsigned i=0;i<len;++i) r[i]=(uint8_t)(reads+i);
        }
        ext_rpc_header(b->reply,fn,(uint8_t)len,b->request[2],EXT_RPC_RESPONSE,0);
        *reply_len=EXT_RPC_HEADER+len;
        ext_session_commit(&slave,b->reply,*reply_len);
        if (fail_after) {
            fail_after=false;wire_error=6;
            if (reset_on_loss) slave=(ext_session){0};
            return false;
        }
        return true;
    }
    ext_rpc_header(b->reply,fn,(uint8_t)len,b->request[2],EXT_RPC_RESPONSE,0);
    *reply_len=EXT_RPC_HEADER+len;
    return true;
}
static void poll_after(uint32_t us) { now+=us;ext_host_poll(); }
int main(int argc,char **argv) {
    if (argc>1) {
        uint8_t p[]={0,0,0,42};
        trap_expected=freeze_worker=true;
        if (!setjmp(fail_stop)) {
            if (!strcmp(argv[1],"queue-timeout")) {
                for(unsigned i=0;i<32;++i) ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,p,4);
                assert(!writes);
                ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,p,4);
            } else ext_host_sync(EXT_FN_VGA_MEM_WRITE,p,4,NULL,0);
            assert(!"expected the waiting notice");
        }
        /* No fail-stop: the platform is told once that the wait goes on. */
        assert(waiting_on==1 && !fault_reason && !writes);
        puts("EXT host client waiting notice: PASS");
        return 0;
    }
    trap_expected=true;mock_core=1;
    if (!setjmp(fail_stop)) {
        ext_host_check_context();
        assert(!"expected invalid core rejection");
    }
    mock_core=0;trap_expected=false;
    ext_host_info info;
    assert(ext_host_video_capabilities()==0);
    assert(ext_host_ready_capabilities()==0);
    ext_host_poll();assert(!init_count && led==4);
    clock_hz=504000000u;
    ext_host_poll();assert(init_count==1 && trials==1 && last_offered==7 && last_return==15);
    poll_after(7999);assert(trials==1);
    peer=true;
    poll_after(1);assert(trials==2 && last_offered==7 && last_return==15 && !last_phase && !ext_host_get_info(&info));
    for(unsigned i=1;i<6;++i) {
        poll_after(8000);
        assert(trials==2+i && last_offered==7 && last_return==(i<3?15u:1u));
        assert(last_phase==i%3 && !ext_host_get_info(&info));
    }
    poll_after(8000);assert(trials==8 && last_offered==6 && last_return==15 && !last_phase);
    assert(ext_host_get_info(&info) && info.link.baud==48000000u && info.vram_kib==512 && info.sram_kib==501);
    assert(ext_host_video_capabilities()==(EXT_CAP_SVGA|EXT_CAP_800X600));
    assert(led==0 && echoes==73 && writes==0);
    unsigned old_echo=echoes;
    poll_after(19999);assert(echoes==old_echo);
    poll_after(1);assert(echoes==old_echo+1);
    uint8_t request[]={0,0,0,42};
    assert(begins==1 && slave.active && !slave.last_fn);
    assert(ext_host_ready_capabilities()==(EXT_CAP_SVGA|EXT_CAP_800X600));
    uint8_t frame[EXT_RPC_HEADER+4];
    ext_rpc_header(frame,EXT_FN_VGA_MEM_WRITE,4,2,EXT_RPC_EXPECT,0);
    assert(!ext_session_accept(&slave,frame,sizeof frame));
    frame[2]=1;assert(ext_session_accept(&slave,frame,sizeof frame));
    ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
    assert(writes==1 && slave.last_tag==1);
    assert(!ext_session_accept(&slave,frame,sizeof frame));
    fail_after=true;
    ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
    assert(writes==2 && slave.last_tag==2 && queries==1 && begins==1);
    fail_before=true;fail_query=true;
    ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
    assert(writes==3 && slave.last_tag==3 && queries==3);
    fail_echo=true;poll_after(20000);fail_echo=false;
    assert(!ext_host_get_info(&info));
    assert(ext_host_ready_capabilities()==0);
    assert(ext_host_video_capabilities()==(EXT_CAP_SVGA|EXT_CAP_800X600));
    ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
    assert(writes==4 && slave.last_tag==4 && queries==4 && begins==1);
    assert(ext_host_ready_capabilities()==(EXT_CAP_SVGA|EXT_CAP_800X600));
    uint8_t reply[EXT_RPC_PAYLOAD];
    fail_after=true;fail_result=true;
    ext_host_sync(EXT_FN_VGA_MEM_READ,request,4,reply,sizeof reply);
    assert(reads==1 && results==2 && slave.last_tag==5);
    assert(ext_host_ready_capabilities()==(EXT_CAP_SVGA|EXT_CAP_800X600));
    for (unsigned i=0;i<sizeof reply;++i) assert(reply[i]==(uint8_t)(1+i));
    for (unsigned i=0;i<600;++i) {
        if (i%7==0) fail_after=true;
        if (i%11==0) fail_before=true;
        ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
        assert(writes==5+i && slave.last_tag==(uint8_t)(6+i));
    }
    /* A burst is copied, not borrowed. No worker runs until the FIFO
     * fills; the critical read waits for every preceding queued write. */
    unsigned before=writes;
    for (unsigned i=0;i<32;++i) {
        request[3]=(uint8_t)i;
        ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,request,4);
    }
    assert(writes==before);
    request[3]=32;
    fail_before=true;
    ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,request,4);
    assert(writes==before+1);
    request[3]=0xff;
    fail_after=true;
    ext_host_sync(EXT_FN_VGA_MEM_READ,request,4,reply,sizeof reply);
    assert(writes==before+33 && reads==2);
    for (unsigned i=0;i<33;++i) assert(write_values[before+i]==i);
    /* Exercise queue wrap, backpressure and recovery repeatedly. */
    before=writes;
    for (unsigned i=0;i<600;++i) {
        request[3]=(uint8_t)i;
        if (i%13==0) fail_before=true;
        if (i%17==0) fail_after=true;
        ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,request,4);
    }
    ext_host_sync(EXT_FN_VGA_MEM_READ,request,4,reply,sizeof reply);
    assert(writes==before+600 && reads==3);
    for (unsigned i=0;i<600;++i) assert(write_values[before+i]==(uint8_t)i);
    /* Earlier FIFO slots precede presentation, which keeps its snapshot
     * across a lost ACK. A following critical call drains both sources. */
    before=writes;
    request[3]=0x81;ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,request,4);
    bg_value=0x82;bg_pending=true;
    poll_after(1000);assert(writes==before+1 && bg_pending);
    fail_after=true;poll_after(1000);assert(bg_inflight);
    bg_value=0xff; /* already claimed snapshot must not change */
    request[3]=0x83;ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
    assert(writes==before+3 && !ext_host_vga_pending());
    assert(write_values[before]==0x81 && write_values[before+1]==0x82 && write_values[before+2]==0x83);
    /* A SLAVE reboot (session inactive after the loss): a new session, the
     * register replay, then the interrupted write again and the guest goes
     * on. No fail-stop. */
    before=writes;
    fail_after=reset_on_loss=true;
    ext_host_enqueue(EXT_FN_VGA_MEM_WRITE,request,4);
    for(unsigned i=0;i<1000;++i) poll_after(1000);
    assert(begins==2 && restore_ops==3 && slave.active);
    assert(writes==before+2 && write_values[before+1]==request[3]);
    assert(ext_host_ready_capabilities()==(EXT_CAP_SVGA|EXT_CAP_800X600));
    request[3]=0x84;
    ext_host_sync(EXT_FN_VGA_MEM_WRITE,request,4,NULL,0);
    assert(writes==before+3 && write_values[before+2]==0x84 && !fault_reason);
    assert(!waiting_on && !waiting_off);
    puts("EXT host client: PASS (600 sync + 633 queued writes, cached read, SLAVE reboot restore)");
}
