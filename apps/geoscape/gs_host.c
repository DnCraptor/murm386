/*
 * Native GEOSCAPE: a host harness. Plays a short script of input and writes
 * chosen frames as raw dumps (768 bytes of palette, then 320x200 pixels).
 *
 *   cc -O2 -o gs_host gs_main.c gs_res.c gs_save.c gs_globe.c gs_host.c
 *   cd <the game's directory> && GS_DUMP=1,29 path/to/gs_host
 *
 * writes frame001.raw and frame029.raw there.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t pal[768];
static int frame;
static int frames = 60;

typedef struct {
    int frame, x, y;
    unsigned buttons;
    int key;
} step;

/* The default script: the clock at 1 Hour, the globe rotated east, a right
 * click to centre on a point, zoomed in twice. */
static const step script[] = {
    {2, 270, 145, GS_MOUSE_LEFT, 0},
    {3, 270, 145, 0, 0},
    {10, 0, 0, 0, GS_KEY_RIGHT},
    {20, 0, 0, 0, 0},
    {30, 100, 60, GS_MOUSE_RIGHT, 0},
    {31, 100, 60, 0, 0},
    {40, 100, 60, 0, GS_KEY_EQUAL},
    {41, 100, 60, 0, 0},
    {42, 100, 60, 0, GS_KEY_EQUAL},
    {43, 100, 60, 0, 0},
};

bool plat_init(void) { return true; }
void plat_shutdown(void) {}

void plat_set_palette(const uint8_t *rgb6, int first, int count)
{
    for (int i = 0; i < count * 3; ++i)
        pal[first * 3 + i] = (uint8_t)(rgb6[i] << 2 | rgb6[i] >> 4);
}

void plat_present(const uint8_t *fb)
{
    const char *list = getenv("GS_DUMP");
    char name[32];
    snprintf(name, sizeof(name), ",%d,", frame);
    if (list) {
        char buf[256];
        snprintf(buf, sizeof(buf), ",%s,", list);
        if (strstr(buf, name)) {
            char path[64];
            snprintf(path, sizeof(path), "frame%03d.raw", frame);
            FILE *f = fopen(path, "wb");
            if (f) {
                fwrite(pal, 1, sizeof(pal), f);
                fwrite(fb, 1, GS_W * GS_H, f);
                fclose(f);
            }
        }
    }
    ++frame;
}

void plat_poll(gs_input *in)
{
    static step cur;
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); ++i)
        if (script[i].frame == frame)
            cur = script[i];
    in->pressed_count = 0;
    if (cur.key && !in->keys[cur.key])
        in->pressed[in->pressed_count++] = (uint8_t)cur.key;
    memset(in->keys, 0, sizeof(in->keys));
    if (cur.key)
        in->keys[cur.key] = true;
    in->mouse_x = cur.x;
    in->mouse_y = cur.y;
    in->buttons = cur.buttons;
}

uint32_t plat_ms(void) { return (uint32_t)frame * 40u; }

bool plat_running(void)
{
    if (getenv("GS_FRAMES"))
        frames = atoi(getenv("GS_FRAMES"));
    return frame < frames;
}

int main(int argc, char **argv) { return gs_main(argc, argv); }
