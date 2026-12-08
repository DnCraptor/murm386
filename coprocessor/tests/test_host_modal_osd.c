/* Real VGA OSD + real EXT lease backend, mocked scratch/transport/hardware.
 * Run with: sh coprocessor/tests/test_host_modal_osd.sh */
#include "vga_osd.h"
#include "gfx_scratch.h"
#include "ext_host_osd.h"
#include "ext_host_client.h"
#include "ext_host_vga.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

uint8_t gfx_buffer[HOST_LOCAL_VIDEO_BYTES];
const uint8_t font_8x16[4096] = { 0x81, 0x01, 0x80 };
int active_start, active_end;
bool SELECT_VGA;
uint32_t conv_color[1024], conv_color2[1024];
static uint8_t original_local[sizeof gfx_buffer];
static uint8_t saved_local[sizeof gfx_buffer];
static uint8_t remote[512u * 1024u], original_remote[sizeof remote];
static uint32_t saved_palette[1024], original_palette[1024];
static int saved_start, saved_end;
static unsigned saves, restores, reads, writes, barriers, refreshes;
static size_t saved_size;
static bool frozen, reject_extended, reject_restore, reject_read;
static uint8_t caps, mode;
static jmp_buf stopped;
static bool expect_fault;

void vga_hw_freeze(bool on) { frozen = on; }
void vga_hw_set_osd_geometry(void) { active_start = 40; active_end = 440; }
void vga_hw_refresh_all(void) { ++refreshes; }

bool gfx_scratch_acquire_ex(size_t offset, size_t bytes, const char *path,
                            const gfx_scratch_seg_t *extra, int count,
                            uint8_t **scratch) {
    assert(frozen && offset == 0 && !strcmp(path, "tmp/osd.vram"));
    assert(bytes == OSD_BUFFER_SIZE || bytes == OSD_BUFFER_SIZE + EXT_OSD_LEASE_BYTES);
    ++saves;
    if (reject_extended && bytes > OSD_BUFFER_SIZE) return false;
    assert(!saved_size);
    assert(count == (SELECT_VGA ? 2 : 3));
    assert(extra[0].ptr == &active_start && extra[1].ptr == &active_end);
    saved_start = active_start; saved_end = active_end;
    if (count == 3) {
        assert(extra[2].ptr == conv_color && extra[2].bytes == sizeof conv_color);
        memcpy(saved_palette, conv_color, sizeof conv_color);
    }
    memcpy(saved_local, gfx_buffer, bytes);
    saved_size = bytes;
    *scratch = gfx_buffer;
    return true;
}
bool gfx_scratch_release_ex(size_t offset, size_t bytes, const char *path,
                            const gfx_scratch_seg_t *extra, int count) {
    assert(frozen && offset == 0 && !strcmp(path, "tmp/osd.vram"));
    assert(bytes == saved_size && !ext_host_osd_active() && mode == EXT_OSD_GUEST);
    assert(extra[0].ptr == &active_start && extra[1].ptr == &active_end);
    assert(count == (SELECT_VGA ? 2 : 3));
    ++restores;
    if (reject_restore) return false;
    memcpy(gfx_buffer, saved_local, bytes);
    active_start = saved_start; active_end = saved_end;
    if (count == 3) memcpy(conv_color, saved_palette, sizeof conv_color);
    saved_size = 0;
    return true;
}

uint8_t ext_host_ready_capabilities(void) { return caps; }
void ext_host_check_context(void) { }
bool ext_host_vram_read(uint32_t off, void *dst, size_t n) {
    assert(frozen && saved_size == OSD_BUFFER_SIZE + EXT_OSD_LEASE_BYTES);
    assert(mode == EXT_OSD_GUEST && off == 0 && n == EXT_OSD_LEASE_BYTES);
    assert(dst == gfx_buffer + OSD_BUFFER_SIZE && !ext_host_osd_active());
    ++reads;
    if (reject_read) return false;
    memcpy(dst, remote, n);
    return true;
}
bool ext_host_vram_write(uint32_t off, const void *src, size_t n) {
    assert(frozen && saved_size == OSD_BUFFER_SIZE + EXT_OSD_LEASE_BYTES);
    assert(ext_host_osd_active() && mode != EXT_OSD_GUEST);
    assert(n && off < EXT_OSD_LEASE_BYTES && n <= EXT_OSD_LEASE_BYTES - off);
    if (mode == EXT_OSD_TEXT) assert(off >= EXT_OSD_CELLS_OFFSET);
    assert(!memcmp(gfx_buffer + OSD_BUFFER_SIZE, original_remote, EXT_OSD_LEASE_BYTES));
    ++writes;
    memcpy(remote + off, src, n);
    return true;
}
void ext_host_sync(uint8_t fn, const void *req, size_t n, void *reply, size_t rn) {
    assert(fn == EXT_FN_OSD_SCANOUT && n == 1 && req && !reply && !rn);
    unsigned next = *(const uint8_t *)req;
    assert(next <= EXT_OSD_TEXT && (mode == next || mode == EXT_OSD_BLANK || next == EXT_OSD_BLANK));
    assert(ext_host_osd_active() && frozen);
    if (next == EXT_OSD_GUEST) assert(!memcmp(remote, original_remote, sizeof remote));
    ++barriers;
    mode = (uint8_t)next;
}
void ext_host_guest_fault(uint8_t fn, unsigned reason, unsigned wire_error) {
    assert(expect_fault && fn == EXT_FN_OSD_SCANOUT && !wire_error);
    assert(reason == EXT_HOST_FAULT_OSD_RESTORE || reason == EXT_HOST_FAULT_SESSION);
    unsigned s0 = saves, r0 = restores, b0 = barriers, w0 = writes, rd0 = reads;
    bool was_active = ext_host_osd_active();
    osd_force_local_fault();
    osd_init(); osd_clear(); osd_print(0, 0, "FAULT", OSD_ATTR_TITLE); osd_show(); osd_present();
    assert(osd_is_visible() && frozen && ext_host_osd_active() == was_active);
    assert(saves == s0 && restores == r0 && barriers == b0 && writes == w0 && reads == rd0);
    if (was_active)
        assert(!memcmp(gfx_buffer + OSD_BUFFER_SIZE, original_remote, EXT_OSD_LEASE_BYTES));
    longjmp(stopped, 1);
}

static void reset_memory(void) {
    assert(!frozen && !saved_size && !ext_host_osd_active() && mode == EXT_OSD_GUEST);
    for (size_t i = 0; i < sizeof gfx_buffer; ++i) gfx_buffer[i] = (uint8_t)(i * 13u + (i >> 8));
    for (size_t i = 0; i < sizeof remote; ++i) remote[i] = (uint8_t)(i * 29u + (i >> 12));
    for (unsigned i = 0; i < 1024; ++i) { conv_color[i] = i * 31u; conv_color2[i] = i * 17u; }
    memcpy(original_local, gfx_buffer, sizeof gfx_buffer);
    memcpy(original_remote, remote, sizeof remote);
    memcpy(original_palette, conv_color, sizeof conv_color);
    active_start = 11; active_end = 411;
    caps = EXT_CAP_SVGA | EXT_CAP_OSD_SCANOUT;
    osd_init();
}
static void draw(bool arm) {
    if (arm) osd_remote_arm();
    osd_clear(); osd_print(0, 0, "HELLO", OSD_ATTR_NORMAL); osd_show();
    assert(osd_is_visible() && frozen);
    osd_present();
}
static void check_closed(void) {
    assert(!frozen && !osd_is_visible() && !saved_size && !ext_host_osd_active());
    assert(mode == EXT_OSD_GUEST && !memcmp(gfx_buffer, original_local, sizeof gfx_buffer));
    assert(!memcmp(remote, original_remote, sizeof remote));
    assert(!memcmp(conv_color, original_palette, sizeof conv_color));
    assert(active_start == 11 && active_end == 411);
}
int main(int argc, char **argv) {
    reset_memory();
    if (argc > 1) {
        expect_fault = true;
        if (!setjmp(stopped)) {
            if (!strcmp(argv[1], "early-fault"))
                ext_host_guest_fault(EXT_FN_OSD_SCANOUT, EXT_HOST_FAULT_SESSION, 0);
            draw(true);
            if (!strcmp(argv[1], "restore-fault")) {
                reject_restore = true;
                osd_hide();
            } else {
                assert(!strcmp(argv[1], "active-fault"));
                ext_host_guest_fault(EXT_FN_OSD_SCANOUT, EXT_HOST_FAULT_SESSION, 0);
            }
            assert(!"expected fatal stop");
        }
        assert(frozen && osd_is_visible());
        if (!strcmp(argv[1], "restore-fault")) {
            assert(!ext_host_osd_active() && !memcmp(remote, original_remote, sizeof remote));
            assert(saved_size == OSD_BUFFER_SIZE + EXT_OSD_LEASE_BYTES);
        } else if (!strcmp(argv[1], "active-fault")) {
            assert(ext_host_osd_active() && mode == EXT_OSD_TEXT);
        } else {
            assert(!saves && !restores && !reads && !writes && !barriers);
        }
        puts("HOST modal OSD fatal diagnostics PASS");
        return 0;
    }
    draw(false); assert(saved_size == OSD_BUFFER_SIZE && !reads); osd_hide(); check_closed();
    reset_memory(); caps = 0; draw(true); assert(saved_size == OSD_BUFFER_SIZE && !reads);
    osd_hide(); check_closed();
    reset_memory(); reject_extended = true; draw(true);
    assert(saved_size == OSD_BUFFER_SIZE && !reads); osd_hide(); check_closed(); reject_extended = false;
    for (unsigned i = 0; i < 4; ++i) {
        reset_memory(); SELECT_VGA = (i & 1u) != 0;
        unsigned r0 = reads, b0 = barriers;
        osd_remote_arm(); osd_clear(); osd_show();
        assert(saved_size == OSD_BUFFER_SIZE + EXT_OSD_LEASE_BYTES);
        if (i == 2) { caps = 0; osd_present(); assert(reads == r0 && barriers == b0); caps = EXT_CAP_OSD_SCANOUT; }
        if (i == 3) { reject_read = true; osd_present(); assert(reads == ++r0 && barriers == b0); reject_read = false; }
        osd_present(); assert(reads == r0 + 1 && barriers == b0 + 2 && mode == EXT_OSD_TEXT);
        assert(!memcmp(gfx_buffer + OSD_BUFFER_SIZE, original_remote, EXT_OSD_LEASE_BYTES));
        osd_draw_box(1, 1, 20, 10, OSD_ATTR_BORDER);
        osd_putchar(79, 24, 'Z', OSD_ATTR_SELECTED); osd_present();
        for (unsigned c = 0; c < EXT_OSD_COLS * EXT_OSD_ROWS; ++c) {
            assert(remote[EXT_OSD_CELLS_OFFSET + c * 4] == gfx_buffer[c * 2]);
            assert(remote[EXT_OSD_CELLS_OFFSET + c * 4 + 1] == gfx_buffer[c * 2 + 1]);
        }
        caps = 0; osd_hide(); check_closed(); assert(barriers == b0 + 5);
    }
    assert(!refreshes);
    puts("HOST modal OSD: local fallback, 4 complete leases, exact local/remote restore PASS");
    return 0;
}
