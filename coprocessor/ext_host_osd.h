#pragma once
#include "svga_rpc.h"

/* Core 0, ordinary thread context only. The caller must keep the guest
 * (including callbacks that write VGA) suspended throughout the lease.
 * A diagnostic/fault screen must not call back into this backend. */
bool ext_host_osd_available(void);
bool ext_host_osd_active(void);

/* backup: caller-owned writable EXT_OSD_LEASE_BYTES or more, live until
 * end returns; must not overlap font or cells. font: 256*16 bytes (HOST
 * LSB-first glyphs). cells: 80*25 character/attribute pairs, row-major.
 * False means no lease was acquired and no remote VRAM was modified.
 * Once transport starts, the ordinary EXT fail-stop rules apply. */
bool ext_host_osd_begin(void *backup, size_t backup_size,
                        const uint8_t *font, const uint8_t *cells);

/* cells points to count consecutive char/attr pairs, starting at cell
 * index first. Returns false for invalid ranges or inactive lease.
 * Success means the writes were acknowledged, not a vblank fence. */
bool ext_host_osd_update(unsigned first, unsigned count, const uint8_t *cells);

/* Restore the whole lease and select guest scanout before returning.
 * No-op if inactive. Only now may the caller release backup/resume guest. */
void ext_host_osd_end(void);
