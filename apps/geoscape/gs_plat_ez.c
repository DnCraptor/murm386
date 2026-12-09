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
#include "dos_guest_ptr.h"
#include "dos_video.h"
#include "dos_yield.h"
#include "ez.h"
#include "sound_hw.h"
#include "tsr_callback.h"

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
static bool graphics_mode;
static bool mouse_present;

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
    set_video_mode(0x13);
    graphics_mode = true;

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

void plat_shutdown(bool to_dos)
{
    if (tsr_installed) {
        set_tsr0_callback(previous_tsr0);
        tsr_installed = false;
    }
    if (mouse_present) {
        /* the driver back to its defaults, as Doom and WINN leave it */
        union REGS r = {0};
        r.w.ax = 0x0000;
        int386(0x33, &r, &r);
        mouse_present = false;
    }
    /*
     * As the original: text mode 3 when it quits to DOS, the screen left as
     * it is for TACTICAL. Not the mode found at the start: under UFO.BAT
     * that is INTRO's 13h (GO.COM's CLS keeps it), and a shell coming back
     * (VC) wrote its panels into a graphics screen, all black.
     */
    if (graphics_mode && to_dos)
        set_video_mode(0x03);
    graphics_mode = false;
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

/* A BIOS key (set 1 scan code in AH, ASCII in AL) as the Linux key code
 * gs.h uses: the same numbers for the main block; the grey keys apart. */
static int bios_key(uint8_t sc, uint8_t al)
{
    if (sc == 0xe0) /* grey Enter and / */
        return al == 0x0d ? 96 : 98;
    if (al == 0xe0 || al == 0) {
        switch (sc) {
        case 0x48: return GS_KEY_UP;
        case 0x50: return GS_KEY_DOWN;
        case 0x4b: return GS_KEY_LEFT;
        case 0x4d: return GS_KEY_RIGHT;
        case 0x49: return GS_KEY_PAGEUP;
        case 0x51: return GS_KEY_PAGEDOWN;
        default: break;
        }
    }
    return sc < 0x59 ? sc : -1;
}

/* Until when a key counts as held: the BIOS gives presses and their
 * repeats, no releases. A little over the repeat period. */
#define KEY_HOLD_MS 120
static uint32_t key_until[128];

void plat_poll(gs_input *in)
{
    /*
     * Each yield services at most 16 guest IRQs, one PS/2 byte each: a
     * frame's worth of mouse packets with the timer's and the keyboard's
     * needs more than one, or the mouse's queue backs up (the pointer then
     * hangs at the screen's edges). Four per poll, as many as 64.
     *
     * The keys are taken from the BIOS keyboard buffer (INT 16h) and the
     * shift flags at 40:17h, as WINN takes them: the yields run the
     * firmware's keyboard poll, which moves every key from the host queue
     * to the guest's keyboard controller, so dos_keyboard_get_event()
     * found none (no key worked). KEYRUS changes AL only; the scan codes
     * stay, and they are what the original reads for a name.
     */
    for (int i = 0; i < 4; ++i)
        dos_yield();
    const uint32_t now = plat_ms();
    volatile uint8_t *bda = (volatile uint8_t *)dos_guest_far_ptr(0x40, 0);
    in->pressed_count = 0;
    while (*(volatile uint16_t *)&bda[0x1a] != *(volatile uint16_t *)&bda[0x1c]) {
        union REGS r = {0};
        r.h.ah = 0x10;
        int386(0x16, &r, &r);
        const int k = bios_key(r.h.ah, r.h.al);
        if (k <= 0 || k >= (int)sizeof(in->keys))
            continue;
        /* a repeat is a press too, as in DOS (a held letter types on) */
        if (in->pressed_count < (int)sizeof(in->pressed))
            in->pressed[in->pressed_count++] = (uint8_t)k;
        key_until[k] = now + KEY_HOLD_MS;
    }
    for (int k = 0; k < (int)sizeof(in->keys); ++k)
        in->keys[k] = (int32_t)(key_until[k] - now) > 0;
    const uint8_t shifts = bda[0x17];
    in->keys[42] = (shifts & 0x02) != 0; /* left Shift */
    in->keys[54] = (shifts & 0x01) != 0; /* right Shift */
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
