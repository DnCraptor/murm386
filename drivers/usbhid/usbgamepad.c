/**
 * murm-286 — USB HID gamepad decoding. See usbgamepad.h.
 *
 * Maps ported from FRANK NES (murmnes).
 */
#include "usbgamepad.h"
#include "tusb_config.h"

#include <string.h>

/*
 * Different HID gamepads lay out their reports differently, so each
 * entry picks a byte index and bitmask per logical button. D-pad
 * decoding has three shapes:
 *   DPAD_AXIS: two analog bytes, 0x00 = min, 0x7F = centre, 0xFF = max
 *   DPAD_HAT:  8-way hat in the low nibble of one byte
 *   DPAD_BITS: four bits in byte 0
 */
typedef enum {
    DPAD_AXIS = 0,
    DPAD_HAT,
    DPAD_BITS,
} dpad_mode_t;

typedef struct { uint8_t byte; uint8_t mask; } btn_bit_t;

typedef struct {
    uint16_t vid;
    uint16_t pid;
    dpad_mode_t dpad_mode;
    uint8_t  dpad_x;
    uint8_t  dpad_y;
    btn_bit_t a, b, x, y, l, r, start, select;
} gamepad_map_t;

// Known HID gamepad maps (ported from murmsnes/scripts/gen_gamepad_maps.py output).
static const gamepad_map_t known_hid_maps[] = {
    // gamepad_0079_0006
    {
        .vid = 0x0079, .pid = 0x0006,
        .dpad_mode = DPAD_AXIS, .dpad_x = 0, .dpad_y = 1,
        .a      = { .byte = 5, .mask = 0x20 },
        .b      = { .byte = 5, .mask = 0x40 },
        .x      = { .byte = 5, .mask = 0x10 },
        .y      = { .byte = 5, .mask = 0x80 },
        .l      = { .byte = 6, .mask = 0x01 },
        .r      = { .byte = 6, .mask = 0x02 },
        .start  = { .byte = 6, .mask = 0x20 },
        .select = { .byte = 6, .mask = 0x10 },
    },
    // gamepad_046D_C219
    {
        .vid = 0x046D, .pid = 0xC219,
        .dpad_mode = DPAD_HAT, .dpad_x = 5, .dpad_y = 0,
        .a      = { .byte = 5, .mask = 0x20 },
        .b      = { .byte = 5, .mask = 0x40 },
        .x      = { .byte = 5, .mask = 0x10 },
        .y      = { .byte = 5, .mask = 0x80 },
        .l      = { .byte = 6, .mask = 0x01 },
        .r      = { .byte = 6, .mask = 0x02 },
        .start  = { .byte = 6, .mask = 0x20 },
        .select = { .byte = 6, .mask = 0x10 },
    },
    // gamepad_081F_E401 (common cheap SNES-clone pad)
    {
        .vid = 0x081F, .pid = 0xE401,
        .dpad_mode = DPAD_AXIS, .dpad_x = 0, .dpad_y = 1,
        .a      = { .byte = 5, .mask = 0x20 },
        .b      = { .byte = 5, .mask = 0x40 },
        .x      = { .byte = 5, .mask = 0x10 },
        .y      = { .byte = 5, .mask = 0x80 },
        .l      = { .byte = 6, .mask = 0x01 },
        .r      = { .byte = 6, .mask = 0x02 },
        .start  = { .byte = 6, .mask = 0x20 },
        .select = { .byte = 6, .mask = 0x10 },
    },
    // gamepad_11FF_3331
    {
        .vid = 0x11FF, .pid = 0x3331,
        .dpad_mode = DPAD_AXIS, .dpad_x = 0, .dpad_y = 1,
        .a      = { .byte = 5, .mask = 0x80 },
        .b      = { .byte = 5, .mask = 0x40 },
        .x      = { .byte = 5, .mask = 0x20 },
        .y      = { .byte = 5, .mask = 0x10 },
        .l      = { .byte = 6, .mask = 0x04 },
        .r      = { .byte = 6, .mask = 0x08 },
        .start  = { .byte = 6, .mask = 0x20 },
        .select = { .byte = 6, .mask = 0x10 },
    },
    // gamepad_2563_0575
    {
        .vid = 0x2563, .pid = 0x0575,
        .dpad_mode = DPAD_HAT, .dpad_x = 2, .dpad_y = 0,
        .a      = { .byte = 0, .mask = 0x04 },
        .b      = { .byte = 0, .mask = 0x02 },
        .x      = { .byte = 0, .mask = 0x08 },
        .y      = { .byte = 0, .mask = 0x01 },
        .l      = { .byte = 0, .mask = 0x10 },
        .r      = { .byte = 0, .mask = 0x20 },
        .start  = { .byte = 1, .mask = 0x02 },
        .select = { .byte = 1, .mask = 0x01 },
    },
    // gamepad_FEED_2320
    {
        .vid = 0xFEED, .pid = 0x2320,
        .dpad_mode = DPAD_HAT, .dpad_x = 5, .dpad_y = 0,
        .a      = { .byte = 6, .mask = 0x01 },
        .b      = { .byte = 6, .mask = 0x02 },
        .x      = { .byte = 6, .mask = 0x08 },
        .y      = { .byte = 6, .mask = 0x04 },
        .l      = { .byte = 6, .mask = 0x10 },
        .r      = { .byte = 6, .mask = 0x20 },
        .start  = { .byte = 7, .mask = 0x08 },
        .select = { .byte = 7, .mask = 0x04 },
    },
};

// Fallback layout for unknown HID pads — same bits as the 0x081F/0xE401
// SNES-clone layout, since most cheap pads look like that.
static const gamepad_map_t fallback_hid_map = {
    .vid = 0, .pid = 0,
    .dpad_mode = DPAD_AXIS, .dpad_x = 0, .dpad_y = 1,
    .a      = { .byte = 5, .mask = 0x20 },
    .b      = { .byte = 5, .mask = 0x40 },
    .x      = { .byte = 5, .mask = 0x10 },
    .y      = { .byte = 5, .mask = 0x80 },
    .l      = { .byte = 6, .mask = 0x01 },
    .r      = { .byte = 6, .mask = 0x02 },
    .start  = { .byte = 6, .mask = 0x20 },
    .select = { .byte = 6, .mask = 0x10 },
};

/*
 * XInput (Xbox) pads are deliberately not handled here. They are not HID
 * devices - they need a separate TinyUSB host class driver
 * (xinput_host.c in murmnes, ~620 lines) plus tusb_config changes. That
 * is a self-contained follow-up rather than something to smuggle into a
 * change that must not disturb the working keyboard path.
 */

static const gamepad_map_t *find_hid_map(uint16_t vid, uint16_t pid) {
    for (size_t i = 0; i < sizeof(known_hid_maps) / sizeof(known_hid_maps[0]); i++) {
        if (known_hid_maps[i].vid == vid && known_hid_maps[i].pid == pid)
            return &known_hid_maps[i];
    }
    return &fallback_hid_map;
}


// Gamepad state — two slots for two USB gamepads

static inline uint16_t eval_btn(const btn_bit_t *b, const uint8_t *report,
                                uint16_t len, uint16_t out_mask) {
    if (b->byte >= len) return 0;
    return (report[b->byte] & b->mask) ? out_mask : 0;
}

/* One entry per HID instance. A pad is only "connected" once it has
 * actually delivered a Joystick/Gamepad report - mounting alone is not
 * enough, since composite devices mount interfaces we never decode. */
typedef struct {
    uint16_t vid, pid;
    const gamepad_map_t *map;
    uint8_t dpad;        /* bit0 U, 1 D, 2 L, 3 R */
    uint16_t buttons;    /* canonical: 0x01 A, 0x02 B, ... */
    uint8_t active;
} gp_slot_t;

static gp_slot_t gp_slots[CFG_TUH_DEVICE_MAX][CFG_TUH_HID];

static gp_slot_t *hid_slot(uint8_t dev_addr, uint8_t instance) {
    if (dev_addr == 0 || dev_addr > CFG_TUH_DEVICE_MAX || instance >= CFG_TUH_HID)
        return NULL;
    return &gp_slots[dev_addr - 1][instance];
}

void usbgamepad_set_ids(uint8_t dev_addr, uint8_t instance,
                         uint16_t vid, uint16_t pid) {
    gp_slot_t *gp = hid_slot(dev_addr, instance);
    if (!gp) return;
    gp->vid = vid;
    gp->pid = pid;
    gp->map = find_hid_map(vid, pid);
}

void usbgamepad_umount(uint8_t dev_addr, uint8_t instance) {
    gp_slot_t *gp = hid_slot(dev_addr, instance);
    if (!gp) return;
    memset(gp, 0, sizeof(*gp));
}

void usbgamepad_report(uint8_t dev_addr, uint8_t instance,
                       const uint8_t *report, uint16_t len) {
    gp_slot_t *gp = hid_slot(dev_addr, instance);
    if (!gp || report == NULL || len < 2) return;
    const gamepad_map_t *m = gp->map ? gp->map : &fallback_hid_map;
    gp->active = 1;

    uint8_t dpad = 0;
    switch (m->dpad_mode) {
    case DPAD_AXIS:
        if (m->dpad_x < len && m->dpad_y < len) {
            if (report[m->dpad_x] < 0x40) dpad |= 0x04;   /* Left  */
            if (report[m->dpad_x] > 0xC0) dpad |= 0x08;   /* Right */
            if (report[m->dpad_y] < 0x40) dpad |= 0x01;   /* Up    */
            if (report[m->dpad_y] > 0xC0) dpad |= 0x02;   /* Down  */
        }
        break;
    case DPAD_HAT:
        if (m->dpad_x < len) {
            /* 0=U 1=UR 2=R 3=DR 4=D 5=DL 6=L 7=UL 8=neutral */
            switch (report[m->dpad_x] & 0x0F) {
            case 0: dpad = 0x01; break;
            case 1: dpad = 0x01 | 0x08; break;
            case 2: dpad = 0x08; break;
            case 3: dpad = 0x02 | 0x08; break;
            case 4: dpad = 0x02; break;
            case 5: dpad = 0x02 | 0x04; break;
            case 6: dpad = 0x04; break;
            case 7: dpad = 0x01 | 0x04; break;
            default: dpad = 0; break;
            }
        }
        break;
    case DPAD_BITS:
        if (report[0] & 0x01) dpad |= 0x01;
        if (report[0] & 0x02) dpad |= 0x02;
        if (report[0] & 0x04) dpad |= 0x04;
        if (report[0] & 0x08) dpad |= 0x08;
        break;
    }
    gp->dpad = dpad;

    uint16_t buttons = 0;
    buttons |= eval_btn(&m->a,      report, len, 0x0001);
    buttons |= eval_btn(&m->b,      report, len, 0x0002);
    buttons |= eval_btn(&m->x,      report, len, 0x0004);
    buttons |= eval_btn(&m->y,      report, len, 0x0008);
    buttons |= eval_btn(&m->l,      report, len, 0x0010);
    buttons |= eval_btn(&m->r,      report, len, 0x0020);
    buttons |= eval_btn(&m->start,  report, len, 0x0040);
    buttons |= eval_btn(&m->select, report, len, 0x0080);
    gp->buttons = buttons;
}

static gp_slot_t xinput_slots[CFG_TUH_DEVICE_MAX][CFG_TUH_XINPUT];

static void set_slot_state(gp_slot_t *gp, uint8_t dpad, uint16_t buttons) {
    gp->dpad = dpad;
    gp->buttons = buttons;
    gp->active = 1;
}

static uint8_t hat_to_dpad(uint8_t hat) {
    switch (hat & 0x0F) {
    case 0: return 0x01;
    case 1: return 0x01 | 0x08;
    case 2: return 0x08;
    case 3: return 0x02 | 0x08;
    case 4: return 0x02;
    case 5: return 0x02 | 0x04;
    case 6: return 0x04;
    case 7: return 0x01 | 0x04;
    default: return 0;
    }
}

static uint8_t axes_to_dpad(uint8_t x, uint8_t y) {
    uint8_t d = 0;
    if (x < 0x40) d |= 0x04;
    if (x > 0xC0) d |= 0x08;
    if (y < 0x40) d |= 0x01;
    if (y > 0xC0) d |= 0x02;
    return d;
}

int usbgamepad_report_special(uint8_t dev_addr, uint8_t instance,
                              const uint8_t *report, uint16_t len) {
    gp_slot_t *gp = hid_slot(dev_addr, instance);
    if (!gp || !report || !len) return 0;
    const uint16_t vid = gp->vid, pid = gp->pid;
    uint8_t dpad = 0;
    uint16_t buttons = 0;

    /* Sony DualShock 4, USB report 0x01. Descriptor is > TinyUSB's small
     * enumeration buffer on this target, so decode the stable wire layout. */
    if (vid == 0x054C && (pid == 0x05C4 || pid == 0x09CC)) {
        if (len < 8 || report[0] != 0x01) return 1;
        const uint8_t *r = report + 1;
        dpad = axes_to_dpad(r[0], r[1]) | hat_to_dpad(r[4]);
        if (r[4] & 0x20) buttons |= 0x0001; /* Cross -> A */
        if (r[4] & 0x40) buttons |= 0x0002; /* Circle -> B */
        if (r[4] & 0x10) buttons |= 0x0004; /* Square -> X */
        if (r[4] & 0x80) buttons |= 0x0008; /* Triangle -> Y */
        if (r[5] & 0x01) buttons |= 0x0010;
        if (r[5] & 0x02) buttons |= 0x0020;
        if (r[5] & 0x20) buttons |= 0x0040; /* Options */
        if (r[5] & 0x10) buttons |= 0x0080; /* Share */
        set_slot_state(gp, dpad, buttons); return 1;
    }

    /* Sony DualSense (PS5), USB report 0x01. */
    if (vid == 0x054C && pid == 0x0CE6) {
        if (len < 11 || report[0] != 0x01) return 1;
        const uint8_t *r = report + 1;
        dpad = axes_to_dpad(r[0], r[1]) | hat_to_dpad(r[7]);
        if (r[7] & 0x20) buttons |= 0x0001;
        if (r[7] & 0x40) buttons |= 0x0002;
        if (r[7] & 0x10) buttons |= 0x0004;
        if (r[7] & 0x80) buttons |= 0x0008;
        if (r[8] & 0x01) buttons |= 0x0010;
        if (r[8] & 0x02) buttons |= 0x0020;
        if (r[8] & 0x20) buttons |= 0x0040;
        if (r[8] & 0x10) buttons |= 0x0080;
        set_slot_state(gp, dpad, buttons); return 1;
    }

    /* Logitech F710 / Cordless RumblePad 2, DirectInput mode. Report ID 1. */
    if (vid == 0x046D && pid == 0xC219) {
        if (len < 8 || report[0] != 0x01) return 1;
        const uint8_t *r = report + 1;
        dpad = axes_to_dpad(r[0], r[1]) | hat_to_dpad(r[4]);
        if (r[4] & 0x20) buttons |= 0x0001; /* A */
        if (r[4] & 0x40) buttons |= 0x0002; /* B */
        if (r[4] & 0x10) buttons |= 0x0004; /* X */
        if (r[4] & 0x80) buttons |= 0x0008; /* Y */
        if (r[5] & 0x01) buttons |= 0x0010;
        if (r[5] & 0x02) buttons |= 0x0020;
        if (r[5] & 0x20) buttons |= 0x0040; /* Start */
        if (r[5] & 0x10) buttons |= 0x0080; /* Back */
        set_slot_state(gp, dpad, buttons); return 1;
    }

    /* Generic DirectInput-style 2563:0575: digital hat plus analog LX/LY.
     * pico-speccy uses both; the old table-only path looked at the hat only,
     * so games calibrating the analog axes never saw stick travel. */
    if (vid == 0x2563 && pid == 0x0575) {
        if (len < 7) return 1;
        const uint8_t *r = report;
        dpad = axes_to_dpad(r[3], r[4]) | hat_to_dpad(r[2]);
        if (r[0] & 0x04) buttons |= 0x0001;
        if (r[0] & 0x02) buttons |= 0x0002;
        if (r[0] & 0x08) buttons |= 0x0004;
        if (r[0] & 0x01) buttons |= 0x0008;
        if (r[0] & 0x10) buttons |= 0x0010;
        if (r[0] & 0x20) buttons |= 0x0020;
        if (r[1] & 0x02) buttons |= 0x0040;
        if (r[1] & 0x01) buttons |= 0x0080;
        set_slot_state(gp, dpad, buttons); return 1;
    }

    /* FEED:2320 composite joystick, report ID 0x07. */
    if (vid == 0xFEED && pid == 0x2320) {
        if (len < 8 || report[0] != 0x07) return 1;
        const uint8_t *r = report + 1;
        dpad = axes_to_dpad(r[0], r[1]) | hat_to_dpad(r[4]);
        if (r[5] & 0x01) buttons |= 0x0001;
        if (r[5] & 0x02) buttons |= 0x0002;
        if (r[5] & 0x08) buttons |= 0x0004;
        if (r[5] & 0x04) buttons |= 0x0008;
        if (r[5] & 0x10) buttons |= 0x0010;
        if (r[5] & 0x20) buttons |= 0x0020;
        if (r[6] & 0x08) buttons |= 0x0040;
        if (r[6] & 0x04) buttons |= 0x0080;
        set_slot_state(gp, dpad, buttons); return 1;
    }

    /* DragonRise / Game Stick Lite 0810:0001 lies about being a boot
     * keyboard/mouse. hid_app switches it back to report protocol and sends
     * the raw report here before the boot-protocol dispatch. */
    if (vid == 0x0810 && pid == 0x0001) {
        if (len < 8 || (report[0] != 0x01 && report[0] != 0x02)) return 1;
        const uint8_t *r = report + 1;
        dpad = axes_to_dpad(r[2], r[3]);
        if (r[4] & 0x40) buttons |= 0x0001; /* A */
        if (r[4] & 0x20) buttons |= 0x0002; /* B */
        if (r[4] & 0x80) buttons |= 0x0004; /* X */
        if (r[4] & 0x10) buttons |= 0x0008; /* Y */
        if (r[5] & 0x01) buttons |= 0x0010;
        if (r[5] & 0x02) buttons |= 0x0020;
        if (r[5] & 0x20) buttons |= 0x0040;
        if (r[5] & 0x10) buttons |= 0x0080;
        set_slot_state(gp, dpad, buttons); return 1;
    }
    return 0;
}

void usbgamepad_xinput_report(uint8_t dev_addr, uint8_t instance,
                               uint16_t b, int16_t lx, int16_t ly,
                               int connected) {
    if (dev_addr == 0 || dev_addr > CFG_TUH_DEVICE_MAX ||
        instance >= CFG_TUH_XINPUT)
        return;
    gp_slot_t *gp = &xinput_slots[dev_addr - 1][instance];
    if (!connected) { memset(gp, 0, sizeof(*gp)); return; }
    uint8_t d = 0;
    if (b & 0x0001) d |= 0x01;
    if (b & 0x0002) d |= 0x02;
    if (b & 0x0004) d |= 0x04;
    if (b & 0x0008) d |= 0x08;
    if (lx < -8000) d |= 0x04;
    if (lx >  8000) d |= 0x08;
    if (ly >  8000) d |= 0x01;
    if (ly < -8000) d |= 0x02;
    uint16_t buttons = 0;
    if (b & 0x1000) buttons |= 0x0001;
    if (b & 0x2000) buttons |= 0x0002;
    if (b & 0x4000) buttons |= 0x0004;
    if (b & 0x8000) buttons |= 0x0008;
    if (b & 0x0100) buttons |= 0x0010;
    if (b & 0x0200) buttons |= 0x0020;
    if (b & 0x0010) buttons |= 0x0040;
    if (b & 0x0020) buttons |= 0x0080;
    set_slot_state(gp, d, buttons);
}

void usbgamepad_xinput_umount(uint8_t dev_addr, uint8_t instance) {
    if (dev_addr == 0 || dev_addr > CFG_TUH_DEVICE_MAX ||
        instance >= CFG_TUH_XINPUT)
        return;
    memset(&xinput_slots[dev_addr - 1][instance], 0,
           sizeof(xinput_slots[dev_addr - 1][instance]));
}

static int nth_active_slot(unsigned wanted, gp_slot_t **out) {
    unsigned n = 0;
    for (unsigned d = 0; d < CFG_TUH_DEVICE_MAX; ++d) {
        for (unsigned i = 0; i < CFG_TUH_HID; ++i) {
            if (!gp_slots[d][i].active) continue;
            if (n++ == wanted) { *out = &gp_slots[d][i]; return 1; }
        }
        for (unsigned i = 0; i < CFG_TUH_XINPUT; ++i) {
            if (!xinput_slots[d][i].active) continue;
            if (n++ == wanted) { *out = &xinput_slots[d][i]; return 1; }
        }
    }
    return 0;
}

int usbgamepad_connected(void) {
    gp_slot_t *gp;
    return nth_active_slot(0, &gp);
}

int usbgamepad_get_full(unsigned pad_index, uint8_t *dpad, uint16_t *buttons) {
    gp_slot_t *gp = NULL;
    int found = nth_active_slot(pad_index, &gp);
    if (dpad) *dpad = found ? gp->dpad : 0;
    if (buttons) *buttons = found ? gp->buttons : 0;
    return found;
}

int usbgamepad_get(unsigned pad_index, int *x, int *y, uint8_t *buttons) {
    gp_slot_t *gp = NULL;
    if (!nth_active_slot(pad_index, &gp)) {
        if (x) *x = 0;
        if (y) *y = 0;
        if (buttons) *buttons = 0;
        return 0;
    }

    int jx = 0, jy = 0;
    if (gp->dpad & 0x04) jx = -1;
    if (gp->dpad & 0x08) jx =  1;
    if (gp->dpad & 0x01) jy = -1;
    if (gp->dpad & 0x02) jy =  1;

    uint8_t jb = 0;
    if (gp->buttons & (0x0001 | 0x0008)) jb |= 0x01;
    if (gp->buttons & (0x0002 | 0x0004)) jb |= 0x02;

    if (x) *x = jx;
    if (y) *y = jy;
    if (buttons) *buttons = jb;
    return 1;
}
