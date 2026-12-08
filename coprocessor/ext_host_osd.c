#include "ext_host_osd.h"
#include "ext_host_client.h"
#include "ext_host_vga.h"

/* Keep only the ownership pointer; storage belongs to the modal caller.
 * The underlying FIFO copies write packets before returning. */
static uint8_t *saved_vram;
enum { CELLS = EXT_OSD_COLS * EXT_OSD_ROWS,
       CHUNK = (EXT_RPC_PAYLOAD - 3u) & ~3u };
_Static_assert((unsigned)CHUNK >= (unsigned)EXT_OSD_CELL_BYTES, "OSD packet too small");
_Static_assert(EXT_OSD_CELL_BYTES == 4 && EXT_OSD_CHAR_HEIGHT == 16 &&
               EXT_OSD_FONT_BYTES == 256 * 32 * 4,
               "OSD font/cell format changed");

bool ext_host_osd_available(void) {
    return (ext_host_ready_capabilities() & EXT_CAP_OSD_SCANOUT) != 0;
}

bool ext_host_osd_active(void) {
    return saved_vram != NULL;
}

static void select_mode(uint8_t mode) {
    /* Sync drains both staged guest work and queued raw writes. Repeating
     * TEXT is a cheap ordering barrier for incremental cell uploads. */
    ext_host_sync(EXT_FN_OSD_SCANOUT, &mode, 1, NULL, 0);
}

static void write_raw(uint32_t offset, const void *src, size_t len) {
    /* All ranges below are fixed/validated before first side effect. An
     * unexpected local rejection must not release a partially used lease. */
    if (!ext_host_vram_write(offset, src, len))
        ext_host_guest_fault(EXT_FN_VRAM_RAW_WRITE, EXT_HOST_FAULT_SESSION, 0);
}

static uint8_t reverse_bits(uint8_t bits) {
    bits = (uint8_t)(((bits & 0x55u) << 1) | ((bits >> 1) & 0x55u));
    bits = (uint8_t)(((bits & 0x33u) << 2) | ((bits >> 2) & 0x33u));
    return (uint8_t)((bits << 4) | (bits >> 4));
}

static void upload_font(const uint8_t *font) {
    uint8_t packet[CHUNK];
    /* 32 physical plane words per glyph, first 16 visible. Stream aligned
     * chunks rather than allocate an expanded 32 KiB font on HOST. */
    for (unsigned off = 0; off < EXT_OSD_FONT_BYTES;) {
        unsigned n = EXT_OSD_FONT_BYTES - off;
        if (n > sizeof packet) n = sizeof packet;
        for (unsigned i = 0; i < n; i += 4) {
            unsigned word = (off + i) / 4u;
            unsigned row = word & 31u;
            packet[i] = packet[i + 1] = packet[i + 3] = 0;
            packet[i + 2] = row < EXT_OSD_CHAR_HEIGHT ?
                reverse_bits(font[(word >> 5) * EXT_OSD_CHAR_HEIGHT + row]) : 0;
        }
        write_raw(off, packet, n);
        off += n;
    }
}

static void upload_cells(unsigned first, unsigned count, const uint8_t *cells) {
    uint8_t packet[CHUNK];
    while (count) {
        unsigned n = count;
        if (n > sizeof packet / EXT_OSD_CELL_BYTES) n = sizeof packet / EXT_OSD_CELL_BYTES;
        for (unsigned i = 0; i < n; ++i) {
            packet[i * 4] = cells[i * 2];
            packet[i * 4 + 1] = cells[i * 2 + 1];
            packet[i * 4 + 2] = packet[i * 4 + 3] = 0;
        }
        write_raw(EXT_OSD_CELLS_OFFSET + first * EXT_OSD_CELL_BYTES,
                  packet, n * EXT_OSD_CELL_BYTES);
        first += n;
        cells += n * 2;
        count -= n;
    }
}

bool ext_host_osd_begin(void *backup, size_t backup_size,
                        const uint8_t *font, const uint8_t *cells) {
    ext_host_check_context();
    if (saved_vram || !backup || backup_size < EXT_OSD_LEASE_BYTES ||
        !font || !cells || !ext_host_osd_available()) return false;

    /* RAW_READ drains previous guest writes. Do not blank or touch VRAM
     * until we have saved the entire physical range. */
    if (!ext_host_vram_read(0, backup, EXT_OSD_LEASE_BYTES)) return false;
    saved_vram = backup;
    select_mode(EXT_OSD_BLANK);
    upload_font(font);
    upload_cells(0, CELLS, cells);
    select_mode(EXT_OSD_TEXT);
    return true;
}

bool ext_host_osd_update(unsigned first, unsigned count, const uint8_t *cells) {
    ext_host_check_context();
    if (!saved_vram || !cells || !count || first >= CELLS || count > CELLS - first)
        return false;
    upload_cells(first, count, cells);
    select_mode(EXT_OSD_TEXT);
    return true;
}

void ext_host_osd_end(void) {
    ext_host_check_context();
    if (!saved_vram) return;
    select_mode(EXT_OSD_BLANK);
    write_raw(0, saved_vram, EXT_OSD_LEASE_BYTES);
    select_mode(EXT_OSD_GUEST);
    saved_vram = NULL;
}
