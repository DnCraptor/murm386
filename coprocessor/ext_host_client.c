#include "ext_host_client.h"
#include "ext_discovery.h"
#include "svga_rpc.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include <string.h>

/* Keep the tested r21 transport unchanged. All state belongs to Core 1. */
static const ext_wire_io io = {ext_sio_send, ext_sio_receive,
    ext_sio_finish_tx, ext_sio_finish_rx, ext_sio_send16, ext_sio_receive16,
    ext_sio_send_block_crc, ext_sio_receive_block};
static ext_wire_buffers buffers;
static ext_host_info info;
static uint8_t tag;
static bool started, init_failed, connected, resuming;
static unsigned offered=7, probe_mask=15, return_limit=15;
static uint32_t next_poll, resume_start;
static unsigned keepalive_pattern;

/* Core 0 owns the request until Core 1 publishes completion. Only the
 * state word is shared atomically; release/acquire publishes the fields
 * and reply bytes. No IRQ producer, no heap, no second wire owner. */
enum { MAIL_IDLE, MAIL_PENDING, MAIL_OK, MAIL_FAILED };
static struct {
    uint32_t state;
    uint8_t fn;
    const void *request;
    void *reply;
    size_t len, reply_len;
} mail;
static bool guest_used, guest_session_lost;


enum { KEEPALIVE_US = 20000, QUALIFY_ROUNDS = 64 };

/* ext_wire validates CRC, function, tag and the reply envelope. This
 * also validates the application status and the exact payload length. */
static bool exchange(uint8_t fn, size_t len, size_t reply_len) {
    size_t n;
    ext_rpc_header(buffers.request, fn, (uint8_t)len, ++tag, EXT_RPC_EXPECT, 0);
    return ext_wire_host(&io, NULL, &buffers, EXT_RPC_HEADER+len, &n) &&
        n == EXT_RPC_HEADER+reply_len && buffers.reply[3] == EXT_RPC_RESPONSE;
}

static uint8_t training_byte(unsigned pattern, unsigned i) {
    if (pattern==0) return (i & 1u) ? 0xff : 0;
    if (pattern==1) return (i & 1u) ? 0x55 : 0xaa;
    return (uint8_t)(i*73u+19u);
}

static bool echo(unsigned pattern) {
    uint8_t *p=buffers.request+EXT_RPC_HEADER;
    for (unsigned i=0;i<EXT_RPC_PAYLOAD;++i) p[i]=training_byte(pattern,i);
    return exchange(EXT_WIRE_TEST_ECHO,EXT_RPC_PAYLOAD,EXT_RPC_PAYLOAD) &&
        memcmp(p,buffers.reply+EXT_RPC_HEADER,EXT_RPC_PAYLOAD)==0;
}

static bool qualify(void) {
    if (!ext_wire_hello(&io,NULL) ||
        !exchange(EXT_WIRE_TEST_BUILD,0,EXT_LINK_BUILD_BYTES) ||
        ext_get16(buffers.reply+EXT_RPC_HEADER)!=EXT_LINK_REVISION)
        return false;
    /* Use the same three patterns and long ECHO trial as the benchmark.
     * Do not execute its VGA exercise, which destroys display state. */
    for (unsigned i=0;i<3u+QUALIFY_ROUNDS;++i)
        if (!echo(i%3u)) return false;
    if (!exchange(EXT_FN_GET_INFO,0,7)) return false;
    const uint8_t *r=buffers.reply+EXT_RPC_HEADER;
    unsigned total=ext_get16(r+2), sram=ext_get16(r+4);
    if (r[0]!=EXT_RPC_VERSION || r[1]!=EXT_RPC_PAYLOAD ||
        total!=512 || sram<=448 || sram>total || !(r[6]&EXT_CAP_SVGA))
        return false;
    info.vram_kib=(uint16_t)total;
    info.sram_kib=(uint16_t)sram;
    info.capabilities=r[6];
    return true;
}

static void lost(void) {
    if (guest_used) guest_session_lost=true;
    connected=false;
    unsigned selected=ext_discovery_best(info.link.masks);
    if (selected<EXT_RATE_COUNT) {
        ext_discovery_resume(&offered,&probe_mask,selected,info.link.mask);
        return_limit=info.link.return_mask;
        resuming=true;
        resume_start=time_us_32();
    } else {
        offered=7; probe_mask=15; return_limit=15; resuming=false;
    }
    ext_sio_idle();
    next_poll=time_us_32()+EXT_DISCOVERY_RETRY_US;
    ext_sio_led(4);
}

bool ext_host_get_info(ext_host_info *out) {
    if (!connected || !out) return false;
    *out=info;
    return true;
}

bool ext_host_call(uint8_t fn, const void *request, size_t len,
                   void *reply, size_t reply_len) {
    if (!connected || len>EXT_RPC_PAYLOAD || reply_len>EXT_RPC_PAYLOAD ||
        (len && !request) || (reply_len && !reply)) return false;
    if (len) memcpy(buffers.request+EXT_RPC_HEADER,request,len);
    if (!exchange(fn,len,reply_len)) {
        /* The peer may have executed the operation before losing the ACK.
         * Requalify only; never retry the failed operation here. */
        lost();
        return false;
    }
    if (reply_len) memcpy(reply,buffers.reply+EXT_RPC_HEADER,reply_len);
    next_poll=time_us_32()+KEEPALIVE_US;
    return true;
}

static void poll_link(void) {
    if (!started) {
        /* Stage 11.1a builds are pinned to 504 MHz. Wait for main to finish
         * the hardware clock configuration before this first call. */
        if (clock_get_hz(clk_sys)!=504000000u) { ext_sio_led(4); return; }
        started=true;
        init_failed=!ext_sio_init();
        next_poll=time_us_32();
    }
    if (init_failed) { ext_sio_led(4); return; }
    uint32_t now=time_us_32();
    if ((int32_t)(now-next_poll)<0) { ext_sio_led(connected ? 0 : 1); return; }
    if (connected) {
        if (!echo(keepalive_pattern++%3u)) lost();
        else next_poll=time_us_32()+KEEPALIVE_US;
        return;
    }
    /* A missing peer is not a failed lane or rate. After the resume window
     * return to a full search, including peers with a different topology. */
    if (resuming && (uint32_t)(now-resume_start)>=EXT_DISCOVERY_RESUME_US) {
        resuming=false; offered=7; probe_mask=15; return_limit=15;
    }
    info=(ext_host_info){0};
    if (ext_sio_discover_host(offered,probe_mask,return_limit,&info.link)) {
        if (qualify()) {
            connected=true; resuming=false; keepalive_pattern=0;
            next_poll=time_us_32()+KEEPALIVE_US;
            ext_sio_led(0);
            return;
        }
        unsigned selected=ext_discovery_best(info.link.masks);
        /* Match the tested benchmark's narrow-return trial first. */
        if (info.link.return_mask!=1) return_limit=1;
        else {
            return_limit=15;
            ext_discovery_reject_trial(&offered,&probe_mask,&resuming,selected);
        }
        ext_sio_idle();
    }
    next_poll=time_us_32()+EXT_DISCOVERY_RETRY_US;
    ext_sio_led(1);
}

void ext_host_poll(void) {
    poll_link();
    if (__atomic_load_n(&mail.state,__ATOMIC_ACQUIRE)!=MAIL_PENDING) return;
    if (!guest_session_lost && !init_failed && !connected) return;
    bool ok=false;
    if (!guest_session_lost && connected) {
        guest_used=true;
        ok=ext_host_call(mail.fn,mail.request,mail.len,mail.reply,mail.reply_len);
    }
    __atomic_store_n(&mail.state,ok?MAIL_OK:MAIL_FAILED,__ATOMIC_RELEASE);
}

void ext_host_sync(uint8_t fn,const void *request,size_t len,
                   void *reply,size_t reply_len) {
    unsigned exception=0;
#if defined(__arm__) || defined(__thumb__)
    __asm volatile ("mrs %0, ipsr" : "=r"(exception));
#endif
    if (get_core_num()!=0 || exception || len>EXT_RPC_PAYLOAD ||
        reply_len>EXT_RPC_PAYLOAD || (len && !request) || (reply_len && !reply) ||
        __atomic_load_n(&mail.state,__ATOMIC_ACQUIRE)!=MAIL_IDLE)
        panic("EXT VGA: invalid RPC context");
    mail.fn=fn; mail.request=request; mail.len=len;
    mail.reply=reply; mail.reply_len=reply_len;
    __atomic_store_n(&mail.state,MAIL_PENDING,__ATOMIC_RELEASE);
    uint32_t start=time_us_32();
    uint32_t state;
    while ((state=__atomic_load_n(&mail.state,__ATOMIC_ACQUIRE))==MAIL_PENDING) {
        /* Keep the caller's buffers alive. An uncertain operation must
         * never return to x86, which could otherwise retry or continue. */
        if ((uint32_t)(time_us_32()-start)>=10000000u)
            panic("EXT VGA: RPC timeout; reset HOST");
        tight_loop_contents();
    }
    if (state!=MAIL_OK) panic("EXT VGA: session lost; reset HOST");
    __atomic_store_n(&mail.state,MAIL_IDLE,__ATOMIC_RELEASE);
}
