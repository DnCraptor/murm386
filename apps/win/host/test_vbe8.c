/* Host regression against the actual DOS VBE8 driver with mocked hardware.
 * cc -std=c11 -Wall -Wextra -Werror -Iapps/win/host/vbe8_mock \
 *    -Iapps/win/ddi apps/win/host/test_vbe8.c \
 *    apps/win/drivers/dos/disp_vbe8.c -o /tmp/test_vbe8
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "winddi.h"
#include "dos.h"
#include "dos_video.h"
#include "conio.h"

static uint8_t vram[512 * 1024];
static uint32_t capacity;           /* the raw interface's; the direct pointer's is: */
static uint32_t local_capacity;
static int is_remote, has_api, supports101, supports103, mode, fail_mode;
static size_t writes, transferred;
static unsigned mode_sets, palette_calls;
static uint8_t palette_first, palette_last;

static uint32_t raw_size(void) { return capacity; }
static int raw_write(uint32_t off, const void *src, size_t len)
{
    assert(src && len && off < capacity && len <= capacity - off);
    memcpy(vram + off, src, len);
    ++writes;
    transferred += len;
    return 1;
}
static const dos_video_raw_api raw = { raw_size, NULL, raw_write };
uint8_t *dos_video_get_buffer(uint32_t *size)
{
    *size = is_remote ? 0 : local_capacity;
    return is_remote ? NULL : vram;
}
const dos_video_raw_api *dos_video_raw(void)
{
    return has_api ? &raw : NULL;
}
int int386(int interrupt, const union REGS *in, union REGS *out)
{
    assert(interrupt == 0x10);
    uint16_t ax = in->w.ax, bx = in->w.bx;
    if (ax == 0x4F03) {
        out->w.ax = 0x004F;
        out->w.bx = (uint16_t)mode;
    } else if (ax == 0x4F02) {
        if ((bx == 0x101 && !supports101) ||
            (bx == 0x103 && !supports103) || bx == fail_mode) {
            out->w.ax = 0x014F;
            return 0;
        }
        mode = bx;
        ++mode_sets;
        memset(vram, 0, sizeof(vram));
        out->w.ax = 0x004F;
    } else if (ax == 0x0F00) {
        out->h.al = mode >= 0x100 ? 0x13 : (uint8_t)mode;
    } else {
        assert(ax < 0x100);
        mode = ax;
        ++mode_sets;
        memset(vram, 0, sizeof(vram));
    }
    return 0;
}
void outp(uint16_t port, uint8_t value)
{
    if (port == 0x3C8) palette_first = value;
    else { assert(port == 0x3C9); palette_last = value; ++palette_calls; }
}
extern const win_display_driver win_disp_vbe8;
static const win_display_driver *const d = &win_disp_vbe8;

static void test_mode(int w, int h, int expected_mode, int previous)
{
    const int indirect = is_remote || (uint32_t)(w*h) > local_capacity;
    mode = previous;
    writes = transferred = 0;
    assert(!d->enable(w, h, 8));
    assert(mode == expected_mode);
    const win_surface *s = d->surface();
    assert(s && s->width == w && s->height == h && s->pitch == w && s->bpp == 8);
    assert((s->bits != vram) == indirect);
    assert(d->enable(w, h, 8) != 0);
    assert(writes == 0);
    for (int i = 0; i < w*h; ++i) s->bits[i] = (uint8_t)(i * 13u + 7u);
    d->flush(0, 0, w, h);
    assert(!memcmp(s->bits, vram, (size_t)w*h));
    assert(writes == (size_t)indirect);
    assert(transferred == (indirect ? (size_t)w*h : 0));
    uint32_t rnd = 0x1853b1u;
    for (unsigned n = 0; n < 96; ++n) {
        rnd = rnd * 1664525u + 1013904223u;
        int l = (int)(rnd % (unsigned)w);
        rnd = rnd * 1664525u + 1013904223u;
        int t = (int)(rnd % (unsigned)h);
        int r = l + 13 < w ? l + 13 : w;
        int b = t + 7 < h ? t + 7 : h;
        for (int y = t; y < b; ++y)
            for (int x = l; x < r; ++x)
                s->bits[y*w+x] ^= (uint8_t)(n + 1);
        size_t before = transferred;
        d->flush(l, t, r, b);
        assert(transferred - before == (indirect ? (size_t)(r-l)*(b-t) : 0));
        assert(!memcmp(s->bits, vram, (size_t)w*h));
    }
    s->bits[0] ^= 1;
    s->bits[w*h-1] ^= 1;
    d->flush(-100, -100, 1, 1);
    d->flush(w-1, h-1, w+100, h+100);
    assert(!memcmp(s->bits, vram, (size_t)w*h));
    size_t before = writes;
    d->flush(0, 0, 0, 1);
    d->flush(w, h, w+1, h+1);
    d->flush(-3, -3, -1, -1);
    assert(writes == before && vram[w*h] == 0);
    const uint8_t rgb[] = {255,128,64, 32,16,8};
    palette_calls = 0;
    d->set_palette(255, 2, rgb);
    assert(palette_calls == 3 && palette_first == 255 && palette_last == 16);
    d->set_palette(-1, 2, rgb);
    assert(palette_calls == 3);
    d->disable();
    assert(mode == previous && d->surface() == NULL);
    d->disable();
    d->flush(0, 0, w, h);
}

int main(void)
{
    mode = 3;
    capacity = local_capacity = 256*1024;
    assert(d->enable(640, 480, 8) != 0 && mode_sets == 0);
    has_api = 1;                    /* single board, VGA 256K */
    assert(d->enable(640, 480, 8) != 0 && mode_sets == 0);
    assert(d->enable(640, 400, 4) != 0 && mode_sets == 0);
    test_mode(640,400,0x100,3);
    test_mode(320,200,0x13,3);
    capacity = sizeof(vram);        /* single board, VGA 512K: 256 KiB are direct */
    supports101 = 1;
    test_mode(640,400,0x100,3);
    test_mode(640,480,0x101,0x100);
    test_mode(320,200,0x13,0x101);
    assert(d->enable(800,600,8) != 0 && d->surface() == NULL);
    supports101 = 0;
    is_remote = 1;
    capacity = sizeof(vram);
    assert(d->enable(640,480,8) != 0 && d->surface() == NULL);
    supports101 = 1;
    test_mode(640,400,0x100,3);
    test_mode(640,480,0x101,0x100);
    assert(d->enable(800,600,8) != 0 && d->surface() == NULL);
    supports103 = 1;
    capacity = 800*600 - 1;
    assert(d->enable(800,600,8) != 0 && d->surface() == NULL);
    capacity = sizeof(vram);
    test_mode(800,600,0x103,0x101);
    test_mode(320,200,0x13,0x101);
    has_api = 0;
    assert(d->enable(640,400,8) != 0);
    has_api = 1;
    fail_mode = 0x100;
    assert(d->enable(640,400,8) != 0 && d->surface() == NULL);
    fail_mode = 0;
    assert(!d->enable(0,0,8) && mode == 0x100);
    d->disable();
    is_remote = 0;
    local_capacity = sizeof(vram);
    test_mode(640,480,0x101,3);
    test_mode(800,600,0x103,3);
    puts("VBE8: PASS (local/remote/VGA 512K, 100h/101h/103h/13h, rectangles, palette, restore)");
    return 0;
}
