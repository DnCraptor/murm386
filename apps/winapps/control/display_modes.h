/* Known WINN display backends. Probe availability without switching modes. */
#ifndef CONTROL_DISPLAY_MODES_H
#define CONTROL_DISPLAY_MODES_H

#include <stdint.h>
#include <stddef.h>

enum {
    DISPLAY_VBE100 = 1u << 0, DISPLAY_VBE101 = 1u << 1,
    DISPLAY_VBE102 = 1u << 2, DISPLAY_VBE103 = 1u << 3,
    DISPLAY_VGA320 = 1u << 4, DISPLAY_VGA800 = 1u << 5
};

typedef struct {
    const char *label, *driver;
    int width, height;
    uint32_t bytes;
    unsigned required;
} control_display_mode;

/* Order matches the built-in VBE8 defaults and VGA320's 240-line default.
 * The external drivers are offered only when their known module is present. */
static const control_display_mode display_modes[] = {
    { "Automatic (built-in VGA/VBE)", "", 0, 0, 0, 0 },
    { "VGA 640x480 (16 colours)", "VGA", 640, 480, 153600, 0 },
    { "VBE 640x400 (256 colours)", "VBE8", 640, 400, 256000, DISPLAY_VBE100 },
    { "VBE 640x480 (256 colours)", "VBE8", 640, 480, 307200, DISPLAY_VBE101 },
    { "VBE 800x600 (256 colours)", "VBE8", 800, 600, 480000, DISPLAY_VBE103 },
    { "VGA 320x200 (256 colours)", "VBE8", 320, 200, 64000, 0 },
    { "VGA800.DRV 800x600 (16 colours)", "VGA800.DRV", 800, 600, 240000,
      DISPLAY_VBE102 | DISPLAY_VGA800 },
    { "VGA320.DRV 320x240 (256 colours)", "VGA320.DRV", 320, 240, 256000,
      DISPLAY_VBE100 | DISPLAY_VGA320 },
    { "VGA320.DRV 320x200 (256 colours)", "VGA320.DRV", 320, 200, 64000,
      DISPLAY_VGA320 },
    { "Custom / keep current", NULL, 0, 0, 0, 0 },
};
#define DISPLAY_COUNT (sizeof(display_modes) / sizeof(display_modes[0]))
#define DISPLAY_CUSTOM (DISPLAY_COUNT - 1u)

static int display_available(unsigned i, uint32_t size, unsigned caps)
{
    const control_display_mode *m = &display_modes[i];
    return m->bytes <= size && (caps & m->required) == m->required;
}

/* ASCII driver identifiers only. Do not depend on the current locale. */
static int display_name_equal(const char *a, const char *b)
{
    for (;;) {
        unsigned x = (unsigned char)*a++, y = (unsigned char)*b++;
        if (x >= 'a' && x <= 'z') x -= 'a' - 'A';
        if (y >= 'a' && y <= 'z') y -= 'a' - 'A';
        if (x != y) return 0;
        if (!x) return 1;
    }
}

/* Identify the saved configuration, not the current framebuffer. Keep
 * unavailable or unknown values as Custom. Legacy empty driver names with
 * complete dimensions follow the old built-in VGA-first selection order. */
static unsigned display_find(const char *driver, int w, int h,
                             uint32_t size, unsigned caps)
{
    if (!*driver && !w && !h) return 0;
    /* VGA320 selects 240 lines when height is omitted, not a fallback. */
    if (display_name_equal(driver, "VGA320.DRV") && !h) h = 240;
    for (unsigned i = 1; i < DISPLAY_CUSTOM; ++i) {
        const control_display_mode *m = &display_modes[i];
        if (!display_available(i, size, caps)) continue;
        if (*driver) {
            if (!display_name_equal(driver, m->driver)) continue;
            if ((w && w != m->width) || (h && h != m->height)) continue;
        } else {
            if (!display_name_equal(m->driver, "VGA") &&
                !display_name_equal(m->driver, "VBE8")) continue;
            if (!w || !h || w != m->width || h != m->height) continue;
        }
        return i;
    }
    return DISPLAY_CUSTOM;
}
#endif
