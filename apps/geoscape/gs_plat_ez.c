/*
 * Native GEOSCAPE: the murm386 platform (a native EZ application).
 *
 * VGA mode 13h through INT 10h, the frame written to the chain-4 video
 * memory through the raw backing API (API v25, local or EXT HOST), the
 * palette through the DAC ports, the mouse through INT 33h, the keyboard
 * from the native key queue, the time from the TSR0 tick (44100 Hz), the
 * music's steps from the same tick, the OPL2 through ports 388h/389h.
 * The sound effects on the emulated Sound Blaster as the native DOOM's
 * (apps/doom/fx_native.c) play: an auto-initialized 8-bit DMA ring in
 * conventional memory filled ahead of the DMA's place, its blocks moved
 * by the polls (murm386 serves the DMA request at the mask's write; no
 * interrupt enters this code).
 */
#include "gs.h"

#include "conio.h"
#include "dos.h"
#include "dos_mem.h"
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
    plat_pcm_stop();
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

/* ------------------------------------------------- the Sound Blaster */

#define PCM_RING 4096u /* a power of 2 */
#define PCM_BLOCK 256u
#define PCM_LEAD 512u

static unsigned sb_port, sb_dma;
static uint8_t *pcm_alloc, *pcm_ring;
static uint32_t pcm_read, pcm_write, pcm_polled;
static bool pcm_on;

static const uint8_t dma_page[4] = {0x87, 0x83, 0x81, 0x82};

static bool dsp_write(uint8_t v)
{
    for (unsigned i = 0; i < 0x10000u; ++i)
        if (!(inp((uint16_t)(sb_port + 0x0c)) & 0x80)) {
            outp((uint16_t)(sb_port + 0x0c), v);
            return true;
        }
    return false;
}

static bool dsp_reset(void)
{
    outp((uint16_t)(sb_port + 0x06), 1);
    for (volatile unsigned d = 0; d < 128u; ++d)
        ;
    outp((uint16_t)(sb_port + 0x06), 0);
    for (unsigned i = 0; i < 0x10000u; ++i)
        if ((inp((uint16_t)(sb_port + 0x0e)) & 0x80) && inp((uint16_t)(sb_port + 0x0a)) == 0xaa)
            return true;
    return false;
}

/* where the DMA reads in the ring */
static uint32_t dma_place(void)
{
    outp(0x0c, 0);
    const unsigned lo = inp((uint16_t)(sb_dma * 2 + 1));
    const unsigned count = lo | (unsigned)inp((uint16_t)(sb_dma * 2 + 1)) << 8;
    return count >= PCM_RING ? pcm_read : (PCM_RING - 1u - count) & (PCM_RING - 1u);
}

static void pcm_fill(void)
{
    uint8_t block[PCM_BLOCK];
    (void)inp((uint16_t)(sb_port + 0x0e)); /* the 8-bit interrupt acknowledged */
    const uint32_t at = dma_place();
    const uint32_t moved = (at - pcm_read) & (PCM_RING - 1u);
    uint32_t ahead = (pcm_write - pcm_read) & (PCM_RING - 1u);
    pcm_read = at;
    if (moved > ahead) { /* behind: on from the DMA's place */
        pcm_write = at;
        ahead = 0;
    } else {
        ahead -= moved;
    }
    while (ahead < PCM_LEAD) {
        gs_sound_mix(block, PCM_BLOCK);
        for (unsigned i = 0; i < PCM_BLOCK; ++i)
            pcm_ring[(pcm_write + i) & (PCM_RING - 1u)] = block[i];
        pcm_write = (pcm_write + PCM_BLOCK) & (PCM_RING - 1u);
        ahead += PCM_BLOCK;
    }
}

/* served 140 times a second as the native DOOM's, at most 4 at once */
static void pcm_poll(void)
{
    if (!pcm_on)
        return;
    const uint32_t now = ticks;
    uint32_t due = (now - pcm_polled) / (TSR0_HZ / 140u);
    if (!due)
        return;
    pcm_polled = now;
    if (due > 4)
        due = 4;
    while (due--) {
        pcm_fill();
        outp(0x0a, (uint8_t)sb_dma); /* the channel unmasked: its request served */
    }
}

bool plat_pcm_start(unsigned rate, unsigned port, unsigned dma)
{
    if (pcm_on || !(sound_hw_mask() & SOUND_HW_SB16) || dma > 3 || dma == 2 || !rate)
        return false;
    sb_port = port;
    sb_dma = dma;
    if (!dsp_reset())
        return false;
    /* not across a 64 KB page: the ring at the next page if it would be */
    pcm_alloc = dos_alloc_low(PCM_RING * 2u - 1u);
    if (!pcm_alloc)
        return false;
    pcm_ring = pcm_alloc;
    if (((uintptr_t)pcm_ring & 0xffffu) > 0x10000u - PCM_RING)
        pcm_ring = (uint8_t *)(((uintptr_t)pcm_ring + 0xffffu) & ~(uintptr_t)0xffffu);
    const uint32_t linear = dos_ptr_linear(pcm_ring);
    if (linear == UINT32_MAX) {
        dos_free_low(pcm_alloc);
        pcm_alloc = pcm_ring = NULL;
        return false;
    }
    for (unsigned i = 0; i < PCM_RING; ++i)
        pcm_ring[i] = 0x80;

    const unsigned count = PCM_RING - 1u;
    outp(0x0a, (uint8_t)(4 | dma));
    outp(0x0c, 0);
    outp(0x0b, (uint8_t)(0x58 | dma)); /* single, auto-initialized, read */
    outp((uint16_t)(dma * 2), (uint8_t)linear);
    outp((uint16_t)(dma * 2), (uint8_t)(linear >> 8));
    outp(dma_page[dma], (uint8_t)(linear >> 16));
    outp((uint16_t)(dma * 2 + 1), (uint8_t)count);
    outp((uint16_t)(dma * 2 + 1), (uint8_t)(count >> 8));
    outp(0x0a, (uint8_t)dma);

    const unsigned tc = 256u - 1000000u / rate, block = PCM_BLOCK - 1u;
    if (!dsp_write(0x40) || !dsp_write((uint8_t)tc) || !dsp_write(0x48) ||
        !dsp_write((uint8_t)block) || !dsp_write((uint8_t)(block >> 8)) || !dsp_write(0xd1) ||
        !dsp_write(0x1c)) {
        outp(0x0a, (uint8_t)(4 | dma));
        dos_free_low(pcm_alloc);
        pcm_alloc = pcm_ring = NULL;
        return false;
    }
    pcm_read = 0;
    pcm_write = PCM_LEAD;
    pcm_polled = ticks;
    pcm_on = true;
    return true;
}

void plat_pcm_stop(void)
{
    if (!pcm_on)
        return;
    pcm_on = false;
    dsp_write(0xda); /* out of the auto-initialized mode */
    dsp_write(0xd0);
    dsp_write(0xd3);
    outp(0x0a, (uint8_t)(4 | sb_dma));
    dos_free_low(pcm_alloc);
    pcm_alloc = pcm_ring = NULL;
}

/* -------------------------------------------------------------- video */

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
    pcm_poll();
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
    gs_ui_clicks(in);
    pcm_poll();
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

/* the original's MPU-401 calls (0x48c04, 0x48c5c), its waits bounded */
#define MPU_DATA 0x330
#define MPU_STATUS 0x331

bool plat_mpu(void)
{
    return (sound_hw_mask() & SOUND_HW_MPU401) != 0;
}

void plat_mpu_command(uint8_t cmd)
{
    for (int i = 0; i < 1000 && (inp(MPU_STATUS) & 0x40); ++i)
        ;
    outp(MPU_STATUS, cmd);
    for (int i = 0; i < 1000 && inp(MPU_DATA) != 0xfe; ++i)
        ;
}

void plat_midi_write(uint8_t b)
{
    for (int i = 0; i < 100000 && (inp(MPU_STATUS) & 0x40); ++i)
        ;
    outp(MPU_DATA, b);
    for (int i = 0; i < 1000 && !(inp(MPU_STATUS) & 0x80); ++i)
        (void)inp(MPU_DATA); /* what it sends back, read away */
}

bool plat_running(void)
{
    return true;
}

int main(int argc, char **argv)
{
    return gs_main(argc, argv);
}
