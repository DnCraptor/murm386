#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ext_sio.h"

/* Single owner: Core 1, ordinary thread context only. No calls from IRQ
 * or Core 0. A false transaction result is NOT permission to retry. */
typedef struct {
    ext_link_config link;
    uint16_t vram_kib, sram_kib;
    uint8_t capabilities;
} ext_host_info;

void ext_host_poll(void);
bool ext_host_get_info(ext_host_info *out);
bool ext_host_call(uint8_t fn, const void *request, size_t len,
                   void *reply, size_t reply_len);

/* Synchronous Core 0 guest call. Waits for the first qualified session.
 * Stops on transport failure or a subsequent session loss; never replays
 * or reports an uncertain write as retryable. Caller buffers stay live. */
void ext_host_sync(uint8_t fn, const void *request, size_t len,
                   void *reply, size_t reply_len);
