#include "ext_host_client.h"
#include "ext_forward_link.h"
#include "svga_rpc.h"
#include "ext_session.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include <string.h>

/* All transport state belongs to Core 1. */
static const ext_wire_io io = {ext_sio_send, ext_sio_receive,
    ext_sio_finish_tx, ext_sio_finish_rx, ext_sio_send16, ext_sio_receive16,
    ext_sio_send_block_crc, ext_sio_receive_block};
#ifdef MURM_EXT_HOST
#define EXT_DATA(name) __attribute__((section(".bss.ext_host_sram." #name)))
#else
#define EXT_DATA(name)
#endif
static ext_wire_buffers buffers EXT_DATA(buffers);
static ext_host_info info;
/* Low byte retains the qualified video capabilities even on link loss.
 * Bit 8 is set only for an established, reconciled guest session.
 * Core 1 alone publishes the complete word; Core 0 only reads it. */
enum { VIDEO_SESSION_READY = 1u << 8 };
static uint32_t video_capabilities EXT_DATA(video_capabilities);
static uint8_t tag;
static bool started, init_failed, connected, resuming;
static unsigned offered=7, probe_mask=EXT_FWD_BENCH, return_limit=15;
static ext_fwd_retry retry;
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
} mail EXT_DATA(mail);
/* Single producer (Core 0), single consumer (Core 1). A slot is owned by
 * the consumer until the exact r22 transaction is acknowledged. The queue
 * stores bytes, never caller pointers. No change to the wire payload. */
enum { QUEUE_SIZE = 32 };
static struct {
    uint8_t fn, len;
    uint8_t data[EXT_RPC_PAYLOAD];
} queue[QUEUE_SIZE] EXT_DATA(queue);
static uint32_t queue_head, queue_tail, queue_failed;
static bool queue_active, background_active; /* Core 1 only */
static uint8_t background_data[EXT_RPC_PAYLOAD] EXT_DATA(background_data);
static uint8_t queue_fault_fn;

static bool session_started, needs_reconcile, pending_sent, guest_session_lost;
static bool slave_restore; /* a rebooted SLAVE gets the registers first */
static uint8_t last_tag, last_fn;
static unsigned guest_wire_error; /* First used-session failure; Core 1 owns it. */
static unsigned mail_wire_error;  /* Published with MAIL_FAILED. */


enum { KEEPALIVE_US = 20000, QUALIFY_ROUNDS = 64 };

/* ext_wire validates CRC, function, tag and the reply envelope. This
 * also validates the application status and the exact payload length. */
static bool exchange_tag(uint8_t fn, size_t len, size_t reply_len,uint8_t seq) {
    size_t n;
    ext_rpc_header(buffers.request, fn, (uint8_t)len, seq, EXT_RPC_EXPECT, 0);
    return ext_wire_host(&io, NULL, &buffers, EXT_RPC_HEADER+len, &n) &&
        n == EXT_RPC_HEADER+reply_len && buffers.reply[3] == EXT_RPC_RESPONSE;
}

static bool exchange(uint8_t fn,size_t len,size_t reply_len) {
    return exchange_tag(fn,len,reply_len,++tag);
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

static void publish_video_session(bool ready) {
    /* Preserve the last qualified low byte even after info is cleared
     * during discovery. Only qualification may change the capabilities. */
    uint32_t caps = __atomic_load_n(&video_capabilities,__ATOMIC_RELAXED) & 0xffu;
    __atomic_store_n(&video_capabilities,caps | (ready ? VIDEO_SESSION_READY : 0u),
                     __ATOMIC_RELEASE);
}

static void lost(void) {
    publish_video_session(false);
    if (session_started && !guest_session_lost) {
        if (!needs_reconcile) guest_wire_error=ext_wire_host_error();
        needs_reconcile=true;
    }
    connected=false;
    unsigned selected=ext_fwd_best(info.link.masks);
    if (selected<EXT_RATE_COUNT) {
        ext_discovery_resume(&offered,&probe_mask,selected,info.link.mask);
        return_limit=info.link.return_mask;
        resuming=true;
        resume_start=time_us_32();
    } else {
        offered=7; probe_mask=EXT_FWD_BENCH; return_limit=15; resuming=false;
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

uint8_t ext_host_video_capabilities(void) {
    return (uint8_t)__atomic_load_n(&video_capabilities,__ATOMIC_ACQUIRE);
}

uint8_t ext_host_ready_capabilities(void) {
    const uint32_t state = __atomic_load_n(&video_capabilities,__ATOMIC_ACQUIRE);
    return state & VIDEO_SESSION_READY ? (uint8_t)state : 0;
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
        resuming=false; offered=7; probe_mask=EXT_FWD_BENCH; return_limit=15;
        ext_fwd_retry_clear(&retry);
    }
    info=(ext_host_info){0};
    if (ext_sio_discover_host(offered,probe_mask,return_limit,retry.phase,&info.link)) {
        if (qualify()) {
            ext_fwd_retry_clear(&retry);
            __atomic_store_n(&video_capabilities,info.capabilities,__ATOMIC_RELEASE);
            connected=true; resuming=false; keepalive_pattern=0;
            next_poll=time_us_32()+KEEPALIVE_US;
            ext_sio_led(0);
            return;
        }
        unsigned selected=ext_fwd_best(info.link.masks);
        ext_fwd_retry_failure(&retry,&offered,&probe_mask,&return_limit,
                              &resuming,selected,info.link.return_mask);
        if (resuming) resume_start=time_us_32();
        ext_sio_idle();
    }
    next_poll=time_us_32()+EXT_DISCOVERY_RETRY_US;
    ext_sio_led(1);
}

/* A SLAVE found rebooted (its session inactive): a new session, then the
 * HOST's register state, each a guest operation of that session. False on
 * any wire or RPC failure; the whole replay is then repeated after the
 * next discovery (slave_restore stays set). */
static bool restore_slave(void) {
    buffers.request[EXT_RPC_HEADER]=1;
    if (!exchange(EXT_WIRE_SESSION_BEGIN,1,0)) return false;
    last_tag=0;last_fn=0;
    uint8_t fn; size_t len;
    for (unsigned i=0;ext_host_vga_restore_step(i,&fn,buffers.request+EXT_RPC_HEADER,&len);++i) {
        const size_t reply_len=fn==EXT_FN_VGA_IO_READ8 ? 1u : 0u;
        if (!exchange_tag(fn,len,reply_len,(uint8_t)(last_tag+1u))) return false;
        last_tag=(uint8_t)(last_tag+1u);last_fn=fn;
    }
    return true;
}

/* Completion is published only after the exact operation is confirmed.
 * The original caller owns its request/reply until then. */
static void complete_mail(void) {
    last_tag=(uint8_t)(last_tag+1u);last_fn=mail.fn;
    if (needs_reconcile) publish_video_session(true);
    pending_sent=false;needs_reconcile=false;guest_wire_error=0;
    __atomic_store_n(&mail.state,MAIL_OK,__ATOMIC_RELEASE);
}
static void fail_mail(void) {
    publish_video_session(false);
    guest_session_lost=true;
    mail_wire_error=guest_wire_error;
    if (__atomic_load_n(&mail.state,__ATOMIC_ACQUIRE)==MAIL_PENDING)
        __atomic_store_n(&mail.state,MAIL_FAILED,__ATOMIC_RELEASE);
}

static void process_mail(void) {
    poll_link();
    bool pending=__atomic_load_n(&mail.state,__ATOMIC_ACQUIRE)==MAIL_PENDING;
    if (guest_session_lost || init_failed) { if (pending) fail_mail(); return; }
    if (!connected) return;
    if (!session_started) {
        buffers.request[EXT_RPC_HEADER]=1;
        if (!exchange(EXT_WIRE_SESSION_BEGIN,1,0)) { lost(); return; }
        session_started=true;
        publish_video_session(true);
        next_poll=time_us_32()+KEEPALIVE_US;
    }
    if (needs_reconcile) {
        if (!exchange(EXT_WIRE_SESSION_QUERY,0,EXT_SESSION_INFO_BYTES)) { lost(); return; }
        const uint8_t *r=buffers.reply+EXT_RPC_HEADER;
        if (!r[0] || slave_restore) {
            /* SLAVE rebooted: its VRAM is gone, the registers come from
             * the HOST, the guest redraws the picture. Any pending
             * operation is sent again below. */
            slave_restore=true;
            if (!restore_slave()) { lost(); return; }
            slave_restore=false;
            needs_reconcile=false;pending_sent=false;
            publish_video_session(true);
            next_poll=time_us_32()+KEEPALIVE_US;
            goto send;
        }
        if (pending_sent && pending && r[1]==(uint8_t)(last_tag+1u) && r[2]==mail.fn) {
            if (r[3]!=mail.reply_len || r[4]) { fail_mail(); return; }
            if (mail.reply_len) {
                /* Fetch the saved reply, not a second VGA read. */
                buffers.request[EXT_RPC_HEADER]=r[1];
                buffers.request[EXT_RPC_HEADER+1]=r[2];
                if (!exchange(EXT_WIRE_SESSION_RESULT,2,mail.reply_len)) { lost(); return; }
                memcpy(mail.reply,buffers.reply+EXT_RPC_HEADER,mail.reply_len);
            }
            next_poll=time_us_32()+KEEPALIVE_US;
            complete_mail();return;
        }
        if (r[1]!=last_tag || r[2]!=last_fn || r[4]) { fail_mail(); return; }
        /* Last acknowledged operation is still last on SLAVE: pending
         * operation was not dispatched. Only now may it be transmitted again. */
        needs_reconcile=false;pending_sent=false;
        publish_video_session(true);
        next_poll=time_us_32()+KEEPALIVE_US;
    }
send:
    if (!pending) return;
    if (mail.len) memcpy(buffers.request+EXT_RPC_HEADER,mail.request,mail.len);
    pending_sent=true;
    if (!exchange_tag(mail.fn,mail.len,mail.reply_len,(uint8_t)(last_tag+1u))) {
        /* A valid RPC error is terminal, unlike an uncertain wire result. */
        if (!ext_wire_host_error()) { fail_mail(); return; }
        lost();return;
    }
    if (mail.reply_len) memcpy(mail.reply,buffers.reply+EXT_RPC_HEADER,mail.reply_len);
    next_poll=time_us_32()+KEEPALIVE_US;
    complete_mail();
}

bool ext_host_background_ready(void) {
    return __atomic_load_n(&queue_tail,__ATOMIC_RELAXED)==
           __atomic_load_n(&queue_head,__ATOMIC_ACQUIRE) &&
           __atomic_load_n(&mail.state,__ATOMIC_ACQUIRE)==MAIL_IDLE;
}

void ext_host_poll(void) {
    /* FIFO order first, then one staged presentation packet. No Core 0
     * service call is needed. The background buffer is immutable until ACK. */
    const uint32_t tail=__atomic_load_n(&queue_tail,__ATOMIC_RELAXED);
    if (!queue_active && !background_active &&
        !__atomic_load_n(&queue_failed,__ATOMIC_RELAXED) &&
        __atomic_load_n(&mail.state,__ATOMIC_ACQUIRE)==MAIL_IDLE) {
        if (tail!=__atomic_load_n(&queue_head,__ATOMIC_ACQUIRE)) {
            const unsigned i=tail & (QUEUE_SIZE-1u);
            mail.fn=queue[i].fn; mail.len=queue[i].len;
            mail.request=queue[i].data; mail.reply=NULL; mail.reply_len=0;
            queue_active=true;
        } else if (ext_host_vga_pending() &&
                   ext_host_vga_next(time_us_32(),&mail.fn,background_data,&mail.len)) {
            mail.request=background_data;mail.reply=NULL;mail.reply_len=0;
            background_active=true;
        }
        if (queue_active || background_active)
            __atomic_store_n(&mail.state,MAIL_PENDING,__ATOMIC_RELEASE);
    }
    process_mail();
    if (!queue_active && !background_active) return;
    const uint32_t state=__atomic_load_n(&mail.state,__ATOMIC_ACQUIRE);
    if (state==MAIL_OK || state==MAIL_FAILED) {
        if (state==MAIL_FAILED) {
            queue_fault_fn=mail.fn;
            __atomic_store_n(&queue_failed,1u,__ATOMIC_RELEASE);
        }
        __atomic_store_n(&mail.state,MAIL_IDLE,__ATOMIC_RELEASE);
        if (queue_active && state==MAIL_OK)
            __atomic_store_n(&queue_tail,tail+1u,__ATOMIC_RELEASE);
        if (background_active) ext_host_vga_complete();
        queue_active=false;background_active=false;
    }
}

void ext_host_check_context(void) {
    unsigned exception=0;
#if defined(__arm__) || defined(__thumb__)
    __asm volatile ("mrs %0, ipsr" : "=r"(exception));
#endif
    if (get_core_num()!=0 || exception)
        panic("EXT VGA: invalid RPC context");
}

__attribute__((weak)) void ext_host_link_waiting(bool waiting) {
    (void)waiting;
}

/* Core 0: no deadline for a SLAVE that has gone away; after this long the
 * platform shows that it waits, and the guest goes on once it is back. */
enum { WAIT_NOTICE_US = 10000000u };
typedef struct { uint32_t start; bool shown; } link_wait;
static void wait_begin(link_wait *w) { w->start=time_us_32(); w->shown=false; }
static void wait_progress(link_wait *w) { w->start=time_us_32(); }
static void wait_check(link_wait *w) {
    if (!w->shown && (uint32_t)(time_us_32()-w->start)>=WAIT_NOTICE_US) {
        w->shown=true;
        ext_host_link_waiting(true);
    }
}
static void wait_end(link_wait *w) {
    if (w->shown) ext_host_link_waiting(false);
}

__attribute__((weak,noreturn)) void ext_host_guest_fault(uint8_t fn,unsigned reason,unsigned wire_error) {
    panic("EXT VGA: fn=%02x reason=%u wire=%u; reset HOST",fn,reason,wire_error);
}

/* Core 0 only. Wait for space (not an ACK for this operation), or drain
 * all preceding writes before a critical access. r22 retries transient
 * failures on Core 1 without notifying the producer. */
static void wait_queue(uint8_t fn,bool drain) {
    const uint32_t head=__atomic_load_n(&queue_head,__ATOMIC_RELAXED);
    uint32_t previous=__atomic_load_n(&queue_tail,__ATOMIC_ACQUIRE);
    link_wait w;
    (void)fn;
    wait_begin(&w);
    for (;;) {
        if (__atomic_load_n(&queue_failed,__ATOMIC_ACQUIRE))
            ext_host_guest_fault(queue_fault_fn,EXT_HOST_FAULT_SESSION,mail_wire_error);
        const uint32_t tail=__atomic_load_n(&queue_tail,__ATOMIC_ACQUIRE);
        if (drain ? head==tail : (uint32_t)(head-tail)<QUEUE_SIZE) break;
        if (tail!=previous) { previous=tail; wait_progress(&w); }
        wait_check(&w);
        tight_loop_contents();
    }
    wait_end(&w);
}

void ext_host_wait_background(void) {
    if (!ext_host_vga_pending()) return;
    link_wait w;
    wait_begin(&w);
    while (ext_host_vga_pending()) {
        if (__atomic_load_n(&queue_failed,__ATOMIC_ACQUIRE))
            ext_host_guest_fault(queue_fault_fn,EXT_HOST_FAULT_SESSION,mail_wire_error);
        wait_check(&w);
        tight_loop_contents();
    }
    wait_end(&w);
    if (__atomic_load_n(&queue_failed,__ATOMIC_ACQUIRE))
        ext_host_guest_fault(queue_fault_fn,EXT_HOST_FAULT_SESSION,mail_wire_error);
}

void ext_host_enqueue(uint8_t fn,const void *request,size_t len) {
    ext_host_check_context();
    if (len>EXT_RPC_PAYLOAD || (len && !request))
        panic("EXT VGA: invalid queued RPC");
    /* A terminal failure is deferred until a real barrier or a full FIFO.
     * Transient failures are reconciled by the consumer before advancing. */
    const uint32_t head=__atomic_load_n(&queue_head,__ATOMIC_RELAXED);
    if ((uint32_t)(head-__atomic_load_n(&queue_tail,__ATOMIC_ACQUIRE))>=QUEUE_SIZE)
        wait_queue(fn,false);
    const unsigned i=head & (QUEUE_SIZE-1u);
    queue[i].fn=fn; queue[i].len=(uint8_t)len;
    if (len) memcpy(queue[i].data,request,len);
    __atomic_store_n(&queue_head,head+1u,__ATOMIC_RELEASE);
}

void ext_host_sync(uint8_t fn,const void *request,size_t len,
                   void *reply,size_t reply_len) {
    ext_host_check_context();
    if (len>EXT_RPC_PAYLOAD ||
        reply_len>EXT_RPC_PAYLOAD || (len && !request) || (reply_len && !reply))
        panic("EXT VGA: invalid RPC context");
    ext_host_vga_flush();
    wait_queue(fn,true);
    if (__atomic_load_n(&mail.state,__ATOMIC_ACQUIRE)!=MAIL_IDLE)
        panic("EXT VGA: invalid RPC context");
    mail.fn=fn; mail.request=request; mail.len=len;
    mail.reply=reply; mail.reply_len=reply_len;
    __atomic_store_n(&mail.state,MAIL_PENDING,__ATOMIC_RELEASE);
    uint32_t state;
    link_wait w;
    wait_begin(&w);
    while ((state=__atomic_load_n(&mail.state,__ATOMIC_ACQUIRE))==MAIL_PENDING) {
        /* Keep the caller's buffers alive. An uncertain operation must
         * never return to x86, which could otherwise retry or continue;
         * it waits for the SLAVE instead, however long. */
        wait_check(&w);
        tight_loop_contents();
    }
    wait_end(&w);
    if (state!=MAIL_OK) ext_host_guest_fault(fn,EXT_HOST_FAULT_SESSION,mail_wire_error);
    __atomic_store_n(&mail.state,MAIL_IDLE,__ATOMIC_RELEASE);
}
