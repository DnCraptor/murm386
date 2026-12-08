/* Native lease tests, independent of the SDK. Run normally and with
 * arguments "write-fault" or "ack-fault" for fail-stop cases:
 * cc -std=c11 -O2 -Wall -Wextra -Werror -Isrc -Icoprocessor \
 *    coprocessor/ext_host_osd.c coprocessor/tests/test_ext_host_osd.c \
 *    -o test_ext_host_osd
 */
#include "../ext_host_osd.h"
#include "../ext_host_client.h"
#include "../ext_host_vga.h"
#include <assert.h>
#include <limits.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#define NCELLS (EXT_OSD_COLS * EXT_OSD_ROWS)
#define PHYSICAL_BYTES (512u * 1024u)
static uint8_t vram[PHYSICAL_BYTES], original[PHYSICAL_BYTES];
static uint8_t queued[EXT_OSD_LEASE_BYTES];
static struct {
    uint8_t before;
    uint8_t bytes[EXT_OSD_LEASE_BYTES];
    uint8_t after;
} backup;
static uint8_t font[256 * EXT_OSD_CHAR_HEIGHT], cells[NCELLS * 2];
static uint8_t caps, mode = EXT_OSD_GUEST;
static unsigned reads, writes, barriers, pending;
static bool reject_read, fail_write, fail_ack, trap_fault;
static jmp_buf fail_stop;

uint8_t ext_host_ready_capabilities(void) { return caps; }
void ext_host_check_context(void) { }
void ext_host_guest_fault(uint8_t fn, unsigned reason, unsigned wire_error) {
    assert(trap_fault && reason == EXT_HOST_FAULT_SESSION && wire_error == 0);
    assert(fn == EXT_FN_VRAM_RAW_WRITE || fn == EXT_FN_OSD_SCANOUT);
    longjmp(fail_stop, 1);
}

bool ext_host_vram_read(uint32_t offset, void *dst, size_t len) {
    assert(mode == EXT_OSD_GUEST && offset == 0 && len == EXT_OSD_LEASE_BYTES);
    assert(!pending && !ext_host_osd_active());
    ++reads;
    if (reject_read) return false;
    memcpy(dst, vram, len);
    memcpy(queued, vram, len);
    return true;
}

bool ext_host_vram_write(uint32_t offset, const void *src, size_t len) {
    assert(mode == EXT_OSD_BLANK || mode == EXT_OSD_TEXT);
    assert(ext_host_osd_active() && len && offset < EXT_OSD_LEASE_BYTES &&
           len <= EXT_OSD_LEASE_BYTES - offset && !(offset & 3u) && !(len & 3u));
    assert(mode != EXT_OSD_TEXT || offset >= EXT_OSD_CELLS_OFFSET);
    assert(!memcmp(backup.bytes, original, EXT_OSD_LEASE_BYTES));
    ++writes;
    if (fail_write) return false;
    /* The real FIFO copies the source before returning; bytes become
     * observable here only at a later synchronous ordering barrier. */
    memcpy(queued + offset, src, len);
    ++pending;
    return true;
}

void ext_host_sync(uint8_t fn, const void *request, size_t len,
                   void *reply, size_t reply_len) {
    assert(fn == EXT_FN_OSD_SCANOUT && request && len == 1 && !reply && !reply_len);
    unsigned next = *(const uint8_t *)request;
    assert(next <= EXT_OSD_TEXT &&
           (mode == next || mode == EXT_OSD_BLANK || next == EXT_OSD_BLANK));
    assert(ext_host_osd_active());
    if (pending) memcpy(vram, queued, sizeof queued);
    pending = 0;
    ++barriers;
    if (next == EXT_OSD_GUEST) {
        assert(!memcmp(vram, original, sizeof vram));
        if (fail_ack) ext_host_guest_fault(fn, EXT_HOST_FAULT_SESSION, 0);
    }
    mode = (uint8_t)next;
}

static void check_font(void) {
    for (unsigned c = 0; c < 256; ++c) {
        for (unsigned y = 0; y < 32; ++y) {
            unsigned off = (c * 32 + y) * 4;
            assert(!vram[off] && !vram[off + 1] && !vram[off + 3]);
            unsigned expected = 0;
            if (y < EXT_OSD_CHAR_HEIGHT) {
                unsigned v = font[c * EXT_OSD_CHAR_HEIGHT + y];
                for (unsigned b = 0; b < 8; ++b)
                    if (v & (1u << b)) expected |= 0x80u >> b;
            }
            assert(vram[off + 2] == expected);
        }
    }
}

static void check_cells(void) {
    for (unsigned i = 0; i < NCELLS; ++i) {
        unsigned off = EXT_OSD_CELLS_OFFSET + i * 4;
        assert(vram[off] == cells[i * 2] && vram[off + 1] == cells[i * 2 + 1]);
        assert(!vram[off + 2] && !vram[off + 3]);
    }
    assert(!memcmp(vram + EXT_OSD_LEASE_BYTES, original + EXT_OSD_LEASE_BYTES,
                   sizeof vram - EXT_OSD_LEASE_BYTES));
}

int main(int argc, char **argv) {
    for (unsigned i = 0; i < sizeof vram; ++i)
        vram[i] = (uint8_t)(i * 93u + (i >> 8) + (i >> 16));
    memcpy(original, vram, sizeof vram);
    for (unsigned i = 0; i < sizeof font; ++i) font[i] = (uint8_t)(i + (i >> 8));
    for (unsigned i = 0; i < sizeof cells; ++i) cells[i] = (uint8_t)(i * 31u + (i >> 8));
    backup.before = 0x36; backup.after = 0xa9;
    assert(!ext_host_osd_available() && !ext_host_osd_active());
    assert(!ext_host_osd_begin(backup.bytes, sizeof backup.bytes, font, cells));
    caps = EXT_CAP_SVGA;
    assert(!ext_host_osd_available());
    assert(!ext_host_osd_begin(backup.bytes, sizeof backup.bytes, font, cells));
    caps |= EXT_CAP_OSD_SCANOUT;
    assert(ext_host_osd_available());
    assert(!ext_host_osd_begin(NULL, sizeof backup.bytes, font, cells));
    assert(!ext_host_osd_begin(backup.bytes, sizeof backup.bytes - 1, font, cells));
    assert(!ext_host_osd_begin(backup.bytes, sizeof backup.bytes, NULL, cells));
    assert(!ext_host_osd_begin(backup.bytes, sizeof backup.bytes, font, NULL));
    assert(!ext_host_osd_update(0, 1, cells));
    ext_host_osd_end();
    assert(!reads && !writes && !barriers);
    reject_read = true;
    assert(!ext_host_osd_begin(backup.bytes, sizeof backup.bytes, font, cells));
    assert(reads == 1 && !writes && !barriers && !ext_host_osd_active());
    assert(!memcmp(vram, original, sizeof vram));
    reject_read = false;

    for (unsigned cycle = 0; cycle < 3; ++cycle) {
        unsigned b0 = barriers, r0 = reads, w0 = writes;
        assert(ext_host_osd_begin(backup.bytes, sizeof backup.bytes, font, cells));
        assert(ext_host_osd_active() && mode == EXT_OSD_TEXT && !pending);
        assert(reads == r0 + 1 && barriers == b0 + 2);
        assert(!memcmp(backup.bytes, original, sizeof backup.bytes));
        check_font(); check_cells();
        assert(!ext_host_osd_begin(backup.bytes, sizeof backup.bytes, font, cells));
        assert(!ext_host_osd_update(0, 0, cells));
        assert(!ext_host_osd_update(NCELLS, 1, cells));
        assert(!ext_host_osd_update(UINT_MAX, 1, cells));
        assert(!ext_host_osd_update(NCELLS - 1, 2, cells));
        assert(!ext_host_osd_update(1, UINT_MAX, cells));
        assert(!ext_host_osd_update(0, 1, NULL));
        assert(reads == r0 + 1 && writes > w0 && barriers == b0 + 2);
        /* Partial updates crossing packet boundaries and the last cell. */
        const unsigned starts[] = {0, 30, 79, NCELLS - 1};
        const unsigned counts[] = {1, 65, 110, 1};
        for (unsigned k = 0; k < sizeof starts / sizeof starts[0]; ++k) {
            unsigned first = starts[k], count = counts[k];
            for (unsigned i = first * 2; i < (first + count) * 2; ++i) cells[i] ^= 0x93;
            assert(ext_host_osd_update(first, count, cells + first * 2));
            assert(!pending && mode == EXT_OSD_TEXT);
            check_font(); check_cells();
        }
        for (unsigned i = 0; i < sizeof cells; ++i) cells[i] ^= 0xff;
        assert(ext_host_osd_update(0, NCELLS, cells));
        check_font(); check_cells();
        assert(barriers == b0 + 7);
        /* Once a lease exists, disappearing readiness must NOT make end
         * skip restoring it. The real sync attempts recovery or fail-stops. */
        caps = 0;
        if (argc > 1) {
            fail_write = !strcmp(argv[1], "write-fault");
            fail_ack = !strcmp(argv[1], "ack-fault");
            assert(fail_write || fail_ack);
            trap_fault = true;
            if (!setjmp(fail_stop)) {
                ext_host_osd_end();
                assert(!"expected fail-stop");
            }
            assert(ext_host_osd_active() && mode == EXT_OSD_BLANK);
            assert(!memcmp(backup.bytes, original, sizeof backup.bytes));
            if (fail_ack) assert(!memcmp(vram, original, sizeof vram));
            puts("EXT HOST OSD: fail-stop retained backup PASS");
            return 0;
        }
        ext_host_osd_end();
        assert(!ext_host_osd_active() && !pending && mode == EXT_OSD_GUEST);
        assert(!memcmp(vram, original, sizeof vram));
        assert(backup.before == 0x36 && backup.after == 0xa9);
        assert(barriers == b0 + 9);
        ext_host_osd_end();
        assert(barriers == b0 + 9);
        caps = EXT_CAP_SVGA | EXT_CAP_OSD_SCANOUT;
    }
    puts("EXT HOST OSD: three complete leases, all glyphs, range checks, exact restore PASS");
    return 0;
}
