/*
 * Native GEOSCAPE: a host harness. Plays a short script of input and writes
 * chosen frames as raw dumps (768 bytes of palette, then 320x200 pixels).
 *
 *   cc -O2 -o gs_host gs_main.c gs_menu.c gs_ui.c gs_res.c gs_save.c gs_globe.c \
 *      gs_music.c gs_sound.c gs_new.c gs_craft.c gs_ufo.c gs_dogfight.c gs_battle.c gs_debrief.c ...
 *      gs_host.c -lm
 *   cd <the game's directory> && GS_DUMP=1,29 path/to/gs_host 1
 *
 * writes frame001.raw and frame029.raw there. GS_SCRIPT replaces the script:
 * "frame,x,y,buttons,key;..." (a step holds until the next one).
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
void plat_shutdown(bool to_dos)
{
    (void)to_dos;
    plat_pcm_stop();
}

void plat_set_palette(const uint8_t *rgb6, int first, int count)
{
    for (int i = 0; i < count * 3; ++i)
        pal[first * 3 + i] = (uint8_t)(rgb6[i] << 2 | rgb6[i] >> 4);
}

/* the sound effects into GS_WAV (raw unsigned 8-bit), a frame's worth at
 * each frame */
static FILE *pcm;
static unsigned pcm_rate;

bool plat_pcm_start(unsigned rate, unsigned port, unsigned dma)
{
    (void)port;
    (void)dma;
    const char *path = getenv("GS_WAV");
    pcm = path ? fopen(path, "wb") : NULL;
    pcm_rate = rate;
    return pcm != NULL;
}

void plat_pcm_stop(void)
{
    if (pcm)
        fclose(pcm);
    pcm = NULL;
}

void plat_present(const uint8_t *fb)
{
    if (pcm) {
        uint8_t buf[2048];
        unsigned n = pcm_rate * 40u / 1000u;
        if (n > sizeof(buf))
            n = sizeof(buf);
        gs_sound_mix(buf, n);
        fwrite(buf, 1, n, pcm);
    }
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

static step custom[64];
static int custom_count = -1;

static void parse_script(void)
{
    const char *s = getenv("GS_SCRIPT");
    custom_count = 0;
    while (s && *s && custom_count < 64) {
        step *c = &custom[custom_count];
        if (sscanf(s, "%d,%d,%d,%u,%d", &c->frame, &c->x, &c->y, &c->buttons, &c->key) == 5)
            ++custom_count;
        s = strchr(s, ';');
        if (s)
            ++s;
    }
}

void plat_poll(gs_input *in)
{
    static step cur;
    if (custom_count < 0)
        parse_script();
    const step *list = custom_count ? custom : script;
    const size_t n = custom_count ? (size_t)custom_count : sizeof(script) / sizeof(script[0]);
    for (size_t i = 0; i < n; ++i)
        if (list[i].frame == frame)
            cur = list[i];
    in->pressed_count = 0;
    if (cur.key && !in->keys[cur.key])
        in->pressed[in->pressed_count++] = (uint8_t)cur.key;
    memset(in->keys, 0, sizeof(in->keys));
    if (cur.key)
        in->keys[cur.key] = true;
    in->mouse_x = cur.x;
    in->mouse_y = cur.y;
    in->buttons = cur.buttons;
    gs_ui_clicks(in);
}

uint32_t plat_ms(void) { return (uint32_t)frame * 40u; }

bool plat_opl(void) { return false; }
void plat_opl_write(uint8_t reg, uint8_t val) { (void)reg; (void)val; }
static FILE *midi_log;
bool plat_mpu(void) { return getenv("GS_MIDI") != NULL; }
void plat_mpu_command(uint8_t cmd)
{
    if (!midi_log && getenv("GS_MIDI"))
        midi_log = fopen(getenv("GS_MIDI"), "wb");
    if (midi_log)
        fprintf(midi_log, "cmd %02x\n", cmd);
}
void plat_midi_write(uint8_t b)
{
    if (midi_log)
        fprintf(midi_log, "%02x\n", b);
}

bool plat_running(void)
{
    if (getenv("GS_FRAMES"))
        frames = atoi(getenv("GS_FRAMES"));
    return frame < frames;
}

int main(int argc, char **argv) { return gs_main(argc, argv); }
