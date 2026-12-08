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

/* Copy a write into the ordered Core 0 -> Core 1 FIFO. The caller may
 * reuse its buffer immediately. Blocks only on backpressure. */
void ext_host_enqueue(uint8_t fn, const void *request, size_t len);

/* Synchronous Core 0 guest call. Drains all queued writes first.
 * Waits for the first qualified session.
 * Recovers after link loss by querying the last completed guest tag.
 * Stops on a lost SLAVE session or inconsistent result. Caller buffers stay live. */
void ext_host_sync(uint8_t fn, const void *request, size_t len,
                   void *reply, size_t reply_len);

/* Same Core 0/thread restriction for the buffered write producer. */
void ext_host_check_context(void);
enum { EXT_HOST_FAULT_TIMEOUT=1, EXT_HOST_FAULT_SESSION=2 };
/* Optional platform override for normal-thread fail-stop diagnostics. */
void ext_host_guest_fault(uint8_t fn,unsigned reason,unsigned wire_error)
    __attribute__((noreturn));
