#ifndef CONTROL_DISPLAY_PROBE_H
#define CONTROL_DISPLAY_PROBE_H

#include "display_modes.h"

#if defined(__arm__) || defined(__thumb__)
#include "dos.h"
#include "dos_phys.h"
#include "dos_video.h"

/* Query the VBE BIOS, not the current resolution. Use a temporary DOS
 * paragraph block for ES:DI, and physical reads so pageable guest RAM is
 * supported. No 4F02h (mode set), palette changes or framebuffer writes. */
static unsigned display_probe_hardware(uint32_t *size)
{
    static const struct {
        uint16_t mode, width, height, pitch;
        uint8_t bpp, planes, model;
        unsigned cap;
    } vbe[] = {
        { 0x100, 640, 400, 640, 8, 1, 4, DISPLAY_VBE100 },
        { 0x101, 640, 480, 640, 8, 1, 4, DISPLAY_VBE101 },
        { 0x102, 800, 600, 100, 4, 4, 3, DISPLAY_VBE102 },
        { 0x103, 800, 600, 800, 8, 1, 4, DISPLAY_VBE103 },
    };
    *size = 0;
    if (!dos_video_get_buffer(size)) *size = 0;
    /* EXT HOST has no local buffer; VGA 512K has more VRAM than that. */
    const dos_video_raw_api *api = dos_video_raw();
    if (api && api->size && api->write && api->size() > *size)
        *size = api->size();
    if (!*size) return 0;

    union REGS r = { 0 };
    r.w.ax = 0x4800;
    r.w.bx = 256 / 16;
    int386(0x21, &r, &r);
    if (r.w.cflag || !r.w.ax) return 0;
    const uint16_t seg = r.w.ax;
    const uint32_t base = (uint32_t)seg << 4;
    unsigned caps = 0;
    for (unsigned i = 0; i < sizeof(vbe) / sizeof(vbe[0]); ++i) {
        struct SREGS sr;
        segread(&sr);
        sr.es = seg;
        r = (union REGS){0};
        r.w.ax = 0x4F01;
        r.w.cx = vbe[i].mode;
        r.w.di = 0;
        int386x(0x10, &r, &r, &sr);
        if (r.w.ax != 0x004F) continue;
        /* Require exactly the layout understood by the supplied drivers. */
        if ((dos_phys_read16(base) & 0x19u) == 0x19u &&
            dos_phys_read16(base + 0x10) == vbe[i].pitch &&
            dos_phys_read16(base + 0x12) == vbe[i].width &&
            dos_phys_read16(base + 0x14) == vbe[i].height &&
            dos_phys_read8(base + 0x18) == vbe[i].planes &&
            dos_phys_read8(base + 0x19) == vbe[i].bpp &&
            dos_phys_read8(base + 0x1B) == vbe[i].model)
            caps |= vbe[i].cap;
    }
    struct SREGS sr;
    segread(&sr);
    sr.es = seg;
    r = (union REGS){0};
    r.w.ax = 0x4900;
    int386x(0x21, &r, &r, &sr);
    return caps;
}
#else
/* The desktop test harness has no DOS/VBE BIOS. Do not claim hardware
 * capabilities based on the dimensions of its synthetic display. */
static unsigned display_probe_hardware(uint32_t *size)
{
    *size = 0;
    return 0;
}
#endif
#endif
