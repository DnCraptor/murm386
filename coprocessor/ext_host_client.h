#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ext_sio.h"

/* Single owner: Core 1, ordinary thread context only. No calls from IRQ
 * or Core 0. */
typedef struct {
    ext_link_config link;
    uint16_t vram_kib, sram_kib;
    uint8_t capabilities;
} ext_host_info;

void ext_host_poll(void);
bool ext_host_get_info(ext_host_info *out);
/* Core 0/1: last successfully qualified capabilities, initially zero.
 * Retained during transport recovery (the SLAVE output is fixed at boot). */
uint8_t ext_host_video_capabilities(void);
/* Same capability snapshot, but zero until BEGIN/QUERY succeeds and while
 * recovering or after terminal failure. Advisory, not a transport lock:
 * a subsequent synchronous call still has the usual fail-stop semantics. */
uint8_t ext_host_ready_capabilities(void);

/* Copy a write into the ordered Core 0 -> Core 1 FIFO. The caller may
 * reuse its buffer immediately. Blocks only on backpressure. */
void ext_host_enqueue(uint8_t fn, const void *request, size_t len);

/* Synchronous Core 0 guest call. Drains all queued writes first.
 * Waits for the first qualified session.
 * Recovers after link loss by querying the last completed guest tag.
 * Stops on a lost SLAVE session or inconsistent result. Caller buffers stay live. */
void ext_host_sync(uint8_t fn, const void *request, size_t len,
                   void *reply, size_t reply_len);

/* Adapter/consumer interface. Core 1 takes a staged packet only after
 * earlier FIFO slots, and retains it until r22 acknowledgement. */
bool ext_host_vga_pending(void);
bool ext_host_vga_next(uint32_t now,uint8_t *fn,uint8_t *data,size_t *len);
/* Core 1, a SLAVE that has rebooted: operation i (from 0) of the replay of
 * the HOST's register state; false after the last one. The VRAM contents
 * are not replayed, the guest redraws them. */
bool ext_host_vga_restore_step(unsigned i,uint8_t *fn,uint8_t *data,size_t *len);
void ext_host_vga_complete(void);
void ext_host_vga_flush(void);
bool ext_host_background_ready(void); /* Core 1, under adapter staging lock */
void ext_host_wait_background(void); /* Core 0, explicit ordering only */

/* Same Core 0/thread restriction for the buffered write producer. */
void ext_host_check_context(void);
enum { EXT_HOST_FAULT_TIMEOUT=1, EXT_HOST_FAULT_SESSION=2,
       EXT_HOST_FAULT_OSD_RESTORE=3 };
/* Optional platform override, Core 0: true when a guest RPC has had no
 * progress for 10 s (the SLAVE is gone; the wait goes on), false when it
 * has completed. */
void ext_host_link_waiting(bool waiting);
/* Optional platform override for normal-thread fail-stop diagnostics. */
void ext_host_guest_fault(uint8_t fn,unsigned reason,unsigned wire_error)
    __attribute__((noreturn));
