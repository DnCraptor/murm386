#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Physical EXT contact IDs, not GPIO bit positions. Keep the r23 low
 * nibble unchanged. This is the wide-link pin plan, NOT a wire format.
 * Unknown assignments are intentionally not included in a GPIO mask. */
typedef uint16_t ext_fwd_mask_t;
enum ext_fwd_lane {
    EXT_FWD_2, EXT_FWD_4, EXT_FWD_6, EXT_FWD_8,
    EXT_FWD_10, EXT_FWD_12, EXT_FWD_14, EXT_FWD_16,
    EXT_FWD_15, EXT_FWD_25, EXT_FWD_28, EXT_FWD_23,
    EXT_FWD_COUNT
};
enum ext_fwd_role {
    EXT_FWD_M1_HOST, EXT_FWD_M2_HOST, EXT_FWD_M2_TEST_SLAVE
};
#define EXT_FWD_BIT(lane) ((ext_fwd_mask_t)(1u << (lane)))
enum { EXT_FWD_LEGACY = 0x000f, EXT_FWD_ALL = 0x0fff };

/* Package restrictions apply independently at each end. M2 HOST is a
 * future profile; the emulator currently only builds an M1 EXT HOST.
 * The target coprocessor will have a separate RX pin map. */
static inline ext_fwd_mask_t ext_fwd_pool(enum ext_fwd_role role, bool rp2350b) {
    switch (role) {
    case EXT_FWD_M1_HOST:
        return EXT_FWD_LEGACY | EXT_FWD_BIT(EXT_FWD_10) |
            (rp2350b ? EXT_FWD_BIT(EXT_FWD_12) : 0) |
            EXT_FWD_BIT(EXT_FWD_14) | EXT_FWD_BIT(EXT_FWD_16) |
            EXT_FWD_BIT(EXT_FWD_28) | EXT_FWD_BIT(EXT_FWD_23);
    case EXT_FWD_M2_HOST:
    case EXT_FWD_M2_TEST_SLAVE:
        return EXT_FWD_LEGACY | EXT_FWD_BIT(EXT_FWD_10) |
            EXT_FWD_BIT(EXT_FWD_12) | EXT_FWD_BIT(EXT_FWD_15) |
            (rp2350b ? EXT_FWD_BIT(EXT_FWD_25) : 0);
    default:
        return 0;
    }
}

/* -1: no confirmed digital GPIO assignment. GP0 on the M2 test SLAVE
 * is temporary; the target board reserves GP0 for QMI CS1. EXT23 is SND L
 * in the current wiring sheet, not GPIO23 (the latter is on EXT36/M1). */
static inline int ext_fwd_gpio(enum ext_fwd_role role, bool rp2350b,
                               unsigned lane) {
    static const int8_t m1[EXT_FWD_COUNT] = {
        14, 15, 16, 17, 18, 19, 20, 21, -1, -1, 29, -1
    };
    static const int8_t m2[EXT_FWD_COUNT] = {
        20, 21, 26, 27, 0, 1, -1, -1, 28, 8, -1, -1
    };
    if (lane >= EXT_FWD_COUNT || !(ext_fwd_pool(role, rp2350b) & EXT_FWD_BIT(lane)))
        return -1;
    return role == EXT_FWD_M1_HOST ? m1[lane] : m2[lane];
}

/* Only these bits can be candidates for training. This is not a claim
 * that the wires are connected or have passed electrical qualification. */
static inline ext_fwd_mask_t ext_fwd_mapped(enum ext_fwd_role role, bool rp2350b) {
    ext_fwd_mask_t mask = 0;
    for (unsigned lane = 0; lane < EXT_FWD_COUNT; ++lane)
        if (ext_fwd_gpio(role, rp2350b, lane) >= 0) mask |= EXT_FWD_BIT(lane);
    return mask;
}

/* PIO GPIO base 0, per-SM IN_BASE rotates the 32-bit input bus. Return
 * false for a reserved/unavailable lane or one outside the sample window.
 * Unrelated GPIOs in that window must always be masked out by the codec. */
static inline bool ext_fwd_window_fits(enum ext_fwd_role role, bool rp2350b,
                                       ext_fwd_mask_t mask, unsigned base,
                                       unsigned width) {
    if (!mask || base >= 32 || !width || width > 32 ||
        (mask & ~ext_fwd_mapped(role, rp2350b))) return false;
    for (unsigned lane = 0; lane < EXT_FWD_COUNT; ++lane) {
        if (!(mask & EXT_FWD_BIT(lane))) continue;
        unsigned pin = (unsigned)ext_fwd_gpio(role, rp2350b, lane);
        if (((pin + 32u - base) & 31u) >= width) return false;
    }
    return true;
}
