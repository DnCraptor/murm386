/*
 * Native GEOSCAPE: the murm386 platform (a native EZ application).
 *
 * VGA mode 13h through INT 10h, the frame written to the chain-4 video
 * memory through the raw backing API (API v25, local or EXT HOST), the
 * palette through the DAC ports, the mouse through INT 33h, the keyboard
 * from the native key queue, the time from the TSR0 tick (44100 Hz), the
 * music's steps from the same tick, the OPL2 through ports 388h/389h.
 */
#include "gs.h"

#include "conio.h"
#include "dos.h"
#include "dos_keyboard.h"
#include "dos_video.h"
#include "dos_yield.h"
#include "ez.h"
#include "sound_hw.h"
#include "tsr_callback.h"

#include <stdio.h>

const native_ez_process_requirements __native_ez_process_requirements = {
    .native_stack_size = 16 * 1024,
    .dos_stack_size = 4096,
    .required_dos_api_version = 25,
};

#define TSR0_HZ 44100u
#define OPL_PORT 0x388

static volatile uint32_t ticks;
static unsigned music_phase;
static tsr_callback_t previous_tsr0;
static bool tsr_installed;
static int saved_mode = -1;
static bool mouse_present;

/*
 * GEOSCAPE.LOG in the game's directory: the steps of leaving, a line each,
 * the file closed after every line (it stays if the machine stops), to find
 * where the exit to DOS hangs.
 */
static void exit_log(const char *step)
{
    FILE *f = fopen("GEOSCAPE.LOG", "a");
    if (!f)
        return;
    fputs(step, f);
    fputs("\r\n", f);
    fclose(f);
}

static void tick(void)
{
    ticks = ticks + 1u;
    music_phase += GS_MUSIC_HZ;
    if (music_phase >= TSR0_HZ) {
        music_phase -= TSR0_HZ;
        gs_music_tick();
    }
    if (previous_tsr0)
        previous_tsr0();
}

static int video_mode(void)
{
    union REGS r = {0};
    r.h.ah = 0x0f;
    int386(0x10, &r, &r);
    return r.h.al & 0x7f;
}

static void set_video_mode(int mode)
{
    union REGS r = {0};
    r.w.ax = (uint16_t)mode;
    int386(0x10, &r, &r);
}

bool plat_init(void)
{
    const dos_video_raw_api *raw = dos_video_raw();
    if (!raw || raw->size() < GS_W * GS_H)
        return false;
    saved_mode = video_mode();
    set_video_mode(0x13);

    union REGS r = {0};
    r.w.ax = 0x0000; /* reset */
    int386(0x33, &r, &r);
    mouse_present = r.w.ax == 0xffff;
    if (mouse_present) {
        r = (union REGS){0};
        r.w.ax = 0x0007; /* horizontal range: 0..639, as mode 13h reports it */
        r.w.cx = 0;
        r.w.dx = 639;
        int386(0x33, &r, &r);
        r = (union REGS){0};
        r.w.ax = 0x0008;
        r.w.cx = 0;
        r.w.dx = 199;
        int386(0x33, &r, &r);
    }

    previous_tsr0 = set_tsr0_callback(tick);
    tsr_installed = true;
    return true;
}

void plat_shutdown(void)
{
    exit_log("shutdown: start");
    if (tsr_installed) {
        set_tsr0_callback(previous_tsr0);
        tsr_installed = false;
        exit_log("shutdown: timer callback restored");
    }
    if (mouse_present) {
        /* the driver back to its defaults, as Doom and WINN leave it */
        union REGS r = {0};
        r.w.ax = 0x0000;
        int386(0x33, &r, &r);
        mouse_present = false;
        exit_log("shutdown: mouse reset");
    }
    if (saved_mode >= 0) {
        set_video_mode(saved_mode);
        saved_mode = -1;
        exit_log("shutdown: text mode");
    }
    exit_log("shutdown: done, returning to DOS");
}

void plat_set_palette(const uint8_t *rgb6, int first, int count)
{
    outp(0x3c8, (uint8_t)first);
    for (int i = 0; i < count * 3; ++i)
        outp(0x3c9, rgb6[i]);
}

void plat_present(const uint8_t *fb)
{
    const dos_video_raw_api *raw = dos_video_raw();
    raw->write(0, fb, GS_W * GS_H);
    dos_yield();
}

void plat_poll(gs_input *in)
{
    dos_keyboard_event_t ev;
    /*
     * Each yield services at most 16 guest IRQs, one PS/2 byte each: a
     * frame's worth of mouse packets with the timer's and the keyboard's
     * needs more than one, or the mouse's queue backs up (the pointer then
     * hangs at the screen's edges). Four per poll, as many as 64.
     */
    for (int i = 0; i < 4; ++i)
        dos_yield();
    in->pressed_count = 0;
    while (dos_keyboard_get_event(&ev, DOS_KEYBOARD_EVENT_CONSUME) > 0) {
        if (ev.keycode < 0 || ev.keycode >= (int)sizeof(in->keys))
            continue;
        if (ev.is_down && !in->keys[ev.keycode] &&
            in->pressed_count < (int)sizeof(in->pressed))
            in->pressed[in->pressed_count++] = (uint8_t)ev.keycode;
        in->keys[ev.keycode] = ev.is_down != 0;
    }
    if (mouse_present) {
        union REGS r = {0};
        r.w.ax = 0x0003;
        int386(0x33, &r, &r);
        in->mouse_x = r.w.cx >> 1;
        in->mouse_y = r.w.dx;
        if (in->mouse_x >= GS_W) in->mouse_x = GS_W - 1;
        if (in->mouse_y >= GS_H) in->mouse_y = GS_H - 1;
        in->buttons = (r.w.bx & 1 ? GS_MOUSE_LEFT : 0) | (r.w.bx & 2 ? GS_MOUSE_RIGHT : 0);
    }
}

uint32_t plat_ms(void)
{
    /* 44100 ticks a second: ms = ticks * 10 / 441 */
    return (uint32_t)((uint64_t)ticks * 10u / 441u);
}

bool plat_opl(void)
{
    return (sound_hw_mask() & SOUND_HW_ADLIB) != 0;
}

void plat_opl_write(uint8_t reg, uint8_t val)
{
    outp(OPL_PORT, reg);
    outp(OPL_PORT + 1, val);
}

bool plat_running(void)
{
    return true;
}

int main(int argc, char **argv)
{
    return gs_main(argc, argv);
}
