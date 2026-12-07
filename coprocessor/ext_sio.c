#include "ext_sio.h"
#include "ext_wire.h"
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/regs/pio.h"
#include "ext_uart.pio.h"
#include "ext_lane_codec.h"
#include "board_config.h"

/* J2.8 and J2.18 are the baseline. J2.2/4/6 are optional, default SLAVE->HOST. */
#if defined(BOARD_M1)
enum { TX = 22, RX = 17, PRIMARY = RX, EXTRA = 16, PIN2 = 14, PIN4 = 15 };
#elif defined(BOARD_M2)
enum { TX = 27, RX = 22, PRIMARY = TX, EXTRA = 26, PIN2 = 20, PIN4 = 21 };
#else
#error EXT bench requires M1 or M2
#endif
/* SIO only for the qualified level handshake and slow discovery bytes.
 * PIO0 is reserved for EXT in both standalone test firmwares. */
enum { RX_TIMEOUT_US = 100000, TURNAROUND_MARGIN_US = 8,
       TX_SM = 0, RX_SM = 1, RX_ERROR_IRQ = 0 };
static uint8_t tx_offset, rx_offset, tx2_offset, rx2_offset, turnaround_period;
static bool pio_active, reversed;
static uint8_t lane_mask, lane_width;
static bool pair_program;
static const uint8_t lane_pins[3] = {PIN2, PIN4, EXTRA};
enum { WIDE_BASE = PRIMARY - 7 };
#if defined(BOARD_M2)
static bool discovery_armed;
#endif
static uint32_t tx_baud, rx_baud;

static uint32_t wide_gpio_mask(uint8_t mask) {
    return (uint32_t)EXT_LANE_MAP(mask, 15u) << WIDE_BASE;
}
static void release_lane(void) {
    // Set SIO direction before returning the mux from PIO. Never drive
    // optional pins between sessions, including failed probes.
    for (unsigned i = 0; i < 3; ++i) {
        gpio_set_dir(lane_pins[i], GPIO_IN);
        gpio_set_function(lane_pins[i], GPIO_FUNC_SIO);
        gpio_disable_pulls(lane_pins[i]);
    }
    lane_mask = 0;
    lane_width = 1;
}
/* Only the selected EXT pins get a PIO mux or direction. In particular,
 * the holes in the M2 window include GP22 (the opposite direction). */
static void wide_dirs(unsigned sm, uint8_t mask, bool output) {
    uint32_t pins = wide_gpio_mask(mask);
    if (pair_program) {
        if (output) pio_sm_set_pins_with_mask(pio0, sm, 0, pins);
        pio_sm_set_consecutive_pindirs(pio0, sm, EXTRA, 2, output);
        return;
    }
    if (output) pio_sm_set_pins_with_mask(pio0, sm, 0, pins);
    for (unsigned i = 0; i < 8; ++i)
        if (pins & (1u << (WIDE_BASE + i)))
            pio_sm_set_consecutive_pindirs(pio0, sm, WIDE_BASE + i, 1, output);
}
static void wide_mux(uint8_t mask) {
    uint32_t pins = wide_gpio_mask(mask);
    for (unsigned i = 0; i < 8; ++i)
        if (pins & (1u << (WIDE_BASE + i))) pio_gpio_init(pio0, WIDE_BASE + i);
}
/* Mask 4 is the UAT-proven contiguous EXT6/8 pair. Keep its original
 * programs and FIFO representation. Only one wide pair is resident at
 * a time: the baseline UART programs stay loaded throughout. */
static const pio_program_t *wide_tx_program(void) {
    return pair_program ? &ext_uart_tx_pair_program : &ext_uart_tx2_program;
}
static const pio_program_t *wide_rx_program(void) {
    return pair_program ? &ext_uart_rx_pair_program : &ext_uart_rx2_program;
}
static bool select_wide_program(bool pair) {
    if (pair == pair_program) return true;
    // Both SMs still execute the narrow programs when WIDEN is called.
    pio_remove_program(pio0, wide_tx_program(), tx2_offset);
    pio_remove_program(pio0, wide_rx_program(), rx2_offset);
    pair_program = pair;
    int a = pio_add_program(pio0, wide_tx_program());
    int b = pio_add_program(pio0, wide_rx_program());
    // PIO0 is exclusively ours; both alternatives fit alongside UART.
    if (a < 0 || b < 0) panic("EXT PIO program allocation");
    tx2_offset = (uint8_t)a;
    rx2_offset = (uint8_t)b;
    return true;
}
static pio_sm_config wide_tx_config(void) {
    return pair_program ? ext_uart_tx_pair_program_get_default_config(tx2_offset) :
        ext_uart_tx2_program_get_default_config(tx2_offset);
}
static pio_sm_config wide_rx_config(void) {
    return pair_program ? ext_uart_rx_pair_program_get_default_config(rx2_offset) :
        ext_uart_rx2_program_get_default_config(rx2_offset);
}
static void wide_config(pio_sm_config *c, bool output) {
    if (pair_program) {
        if (output) {
            sm_config_set_out_pins(c, EXTRA, 2);
            sm_config_set_set_pins(c, EXTRA, 2);
        } else sm_config_set_in_pins(c, EXTRA);
    } else if (output) {
        sm_config_set_out_pins(c, WIDE_BASE, 8);
        sm_config_set_set_pins(c, PRIMARY, 1);
    } else {
        sm_config_set_in_pins(c, WIDE_BASE);
        sm_config_set_jmp_pin(c, PRIMARY);
    }
}
static void wide_counter(unsigned sm, uint8_t mask) {
    if (!pair_program)
        pio_sm_exec(pio0, sm, pio_encode_set(pio_y, EXT_LANE_SYMBOLS(mask) - 1u));
}

/* 16.8 divider, rounded to nearest representable value. Reject rather
 * than silently clamp a rate that is too high for this local clock. */
static bool set_divider(pio_sm_config *c, uint32_t baud) {
    if (!baud) return false;
    uint64_t denominator = 8ull * baud;
    uint32_t div = (uint32_t)(((uint64_t)clock_get_hz(clk_sys) * 256u + denominator / 2u) / denominator);
    if (div < 256u || div > 0xffffffu) return false;
    sm_config_set_clkdiv_int_frac8(c, div >> 8, (uint8_t)div);
    return true;
}
bool ext_sio_set_rate(uint8_t tx_rate, uint8_t rx_rate) {
    return ext_sio_set_baud(ext_wire_baud(tx_rate), ext_wire_baud(rx_rate));
}
bool ext_sio_set_baud(uint32_t tx, uint32_t rx) {
    pio_sm_config tc = ext_uart_tx_program_get_default_config(tx_offset);
    pio_sm_config rc = ext_uart_rx_program_get_default_config(rx_offset);
    if (!set_divider(&tc, tx) || !set_divider(&rc, rx)) return false;
    sm_config_set_out_pins(&tc, TX, 1);
    sm_config_set_sideset_pins(&tc, TX);
    sm_config_set_out_shift(&tc, true, false, 32);
    sm_config_set_fifo_join(&tc, PIO_FIFO_JOIN_TX);
    sm_config_set_in_pins(&rc, RX);
    sm_config_set_jmp_pin(&rc, RX);
    sm_config_set_in_shift(&rc, true, false, 32);
    sm_config_set_fifo_join(&rc, PIO_FIFO_JOIN_RX);
    if (pio_sm_init(pio0, TX_SM, tx_offset, &tc) ||
        pio_sm_init(pio0, RX_SM, rx_offset, &rc)) return false;
    pio_sm_set_pins_with_mask(pio0, TX_SM, 0, 1u << TX);
    pio_sm_set_consecutive_pindirs(pio0, TX_SM, TX, 1, true);
    pio_sm_set_consecutive_pindirs(pio0, RX_SM, RX, 1, false);
    pio_interrupt_clear(pio0, RX_ERROR_IRQ);
    pio_gpio_init(pio0, TX);
    pio_gpio_init(pio0, RX);
    pio_sm_set_enabled(pio0, RX_SM, true);
    pio_sm_set_enabled(pio0, TX_SM, true);
    tx_baud = tx;
    rx_baud = rx;
    pio_active = true;
#if defined(BOARD_M1)
    // Let SLAVE enable PIO before the first fast start (also covers the
    // last SIO rate-echo byte when using adaptive negotiation).
    busy_wait_us_32(2000);
#endif
    return true;
}
static void discovery_rate(void) {
    ext_sio_idle();
    turnaround_period = 0;
}

bool ext_sio_init(void) {
    gpio_init(RX);
    gpio_set_dir(RX, GPIO_IN);
    gpio_pull_down(RX);
    gpio_init(TX);
    gpio_pull_down(TX);
    gpio_put(TX, 0);
    gpio_set_dir(TX, GPIO_IN);
    for (unsigned i = 0; i < 3; ++i) gpio_init(lane_pins[i]);
    release_lane();
    pio_sm_claim(pio0, TX_SM);
    pio_sm_claim(pio0, RX_SM);
    int a = pio_add_program(pio0, &ext_uart_tx_program);
    if (a < 0) return false;
    int b = pio_add_program(pio0, &ext_uart_rx_program);
    if (b < 0) return false;
    tx_offset = (uint8_t)a;
    rx_offset = (uint8_t)b;
    // Both directions must be available on either board after REVERSE.
    int c = pio_add_program(pio0, &ext_uart_tx2_program);
    if (c < 0) return false;
    int d = pio_add_program(pio0, &ext_uart_rx2_program);
    if (d < 0) return false;
    tx2_offset = (uint8_t)c;
    rx2_offset = (uint8_t)d;
    return true;
}
static bool drain_tx(void) {
    uint32_t start = time_us_32();
    while (!pio_sm_is_tx_fifo_empty(pio0, TX_SM)) {
        if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) return false;
        tight_loop_contents();
    }
    // At most one byte in the shifter; 16 symbols covers either format.
    busy_wait_us_32((16000000u + tx_baud - 1u) / tx_baud + 2u);
    return true;
}
#if defined(BOARD_M1)
uint8_t ext_sio_lane_sample(void) {
    uint8_t levels = 0;
    for (unsigned i = 0; i < 3; ++i) gpio_pull_down(lane_pins[i]);
    busy_wait_us_32(32);
    for (unsigned i = 0; i < 3; ++i) {
        if (gpio_get(lane_pins[i])) levels |= 1u << i;
        gpio_disable_pulls(lane_pins[i]);
    }
    return levels;
}
#else
bool ext_sio_lane_drive(uint8_t drive, uint8_t high, uint8_t *levels) {
    if (!pio_active || lane_mask || reversed || drive > EXT_LANE_ALL ||
        (high & ~drive) || (drive && (drive & (drive - 1u)))) return false;
    // Probe only one dedicated output at a time. All other optional
    // pins remain Hi-Z, so the probe cannot drive them against each other.
    release_lane();
    for (unsigned i = 0; i < 3; ++i) if (drive & (1u << i)) {
        gpio_put(lane_pins[i], (high & (1u << i)) != 0);
        gpio_set_dir(lane_pins[i], GPIO_OUT);
    }
    busy_wait_us_32(32);
    *levels = 0;
    for (unsigned i = 0; i < 3; ++i)
        if (gpio_get(lane_pins[i])) *levels |= 1u << i;
    return true;
}
#endif
bool ext_sio_lane_widen(uint32_t baud, uint8_t mask) {
    if (!pio_active || lane_mask || reversed || !mask || mask > EXT_LANE_ALL ||
        baud < 9615u || baud > 63000000u) return false;
    if (!select_wide_program(mask == 4u)) return false;
#if defined(BOARD_M1)
    pio_sm_config c = wide_rx_config();
    if (!set_divider(&c, baud)) return false;
    wide_config(&c, false);
    sm_config_set_in_shift(&c, true, false, 32);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    if (pio_sm_init(pio0, RX_SM, rx2_offset, &c)) return false;
    wide_counter(RX_SM, mask);
    for (unsigned i = 0; i < 3; ++i)
        if (mask & (1u << i)) gpio_pull_down(lane_pins[i]);
    wide_dirs(RX_SM, mask, false);
    pio_interrupt_clear(pio0, RX_ERROR_IRQ);
    wide_mux(mask);
    pio_sm_set_enabled(pio0, RX_SM, true);
    rx_baud = baud;
#else
    pio_sm_config c = wide_tx_config();
    if (!set_divider(&c, baud) || !drain_tx()) return false;
    wide_config(&c, true);
    sm_config_set_out_shift(&c, true, false, 32);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    if (pio_sm_init(pio0, TX_SM, tx2_offset, &c)) return false;
    wide_counter(TX_SM, mask);
    wide_dirs(TX_SM, mask, true);
    wide_mux(mask);
    pio_sm_set_enabled(pio0, TX_SM, true);
    tx_baud = baud;
#endif
    lane_mask = mask;
    lane_width = EXT_LANE_WIDTH(mask);
    return true;
}
/* Disconnect all drivers before mux/direction changes. Optional pins are released
 * first, so observing release of the primary pin also orders that release. */
static void release_bus(void) {
    pio_sm_set_enabled(pio0, TX_SM, false);
    pio_sm_set_enabled(pio0, RX_SM, false);
    release_lane();
    gpio_set_dir(TX, GPIO_IN);
    gpio_set_dir(RX, GPIO_IN);
    gpio_set_function(TX, GPIO_FUNC_SIO);
    gpio_set_function(RX, GPIO_FUNC_SIO);
    gpio_disable_pulls(TX);
    gpio_disable_pulls(RX);
    pio_active = false;
}
void ext_sio_idle(void) {
    if (pio_active) (void)drain_tx();
    release_bus();
    // Do not drive the default TX here: the peer might still be in the
    // reversed session. The HOST recovery delay precedes discovery.
    gpio_pull_down(TX);
    gpio_pull_down(RX);
    gpio_put(TX, 0);
    reversed = false;
#if defined(BOARD_M2)
    discovery_armed = false;
#endif
}
bool ext_sio_can_reverse(void) {
    return pio_active && lane_mask && !reversed;
}
static bool wait_pin(unsigned pin, bool high, uint32_t timeout) {
    uint32_t start = time_us_32();
    while (gpio_get(pin) != high) {
        if ((uint32_t)(time_us_32() - start) >= timeout) return false;
        tight_loop_contents();
    }
    return true;
}
/* The old and new directions each get an explicit SIO level exchange.
 * Never arm a UART receiver against a floating new transmitter. The
 * old sender drives an ACK high, then low, before releasing its pads.
 * The new sender waits a guard after the observed low before driving.
 * Both peers must participate; this is not electrical fault protection. */
enum { REVERSE_TIMEOUT_US = 20000, REVERSE_GUARD_US = 64 };
static uint8_t reverse_stage;
unsigned ext_sio_reverse_stage(void) { return reverse_stage; }
static void sio_output(unsigned pin, bool high) {
    gpio_put(pin, high);
    gpio_set_dir(pin, GPIO_OUT);
}
bool ext_sio_reverse(void) {
    reverse_stage = 1;
    if (!ext_sio_can_reverse() || !drain_tx()) return false;
    const uint32_t tx = rx_baud, rx = tx_baud;
    const uint8_t mask = lane_mask;
#if defined(BOARD_M1)
    release_bus();
    gpio_pull_down(RX);
    sio_output(TX, false);
    busy_wait_us_32(2000);
    reverse_stage = 2;
    if (!wait_pin(RX, false, REVERSE_TIMEOUT_US)) goto failed;
    gpio_put(TX, 1);
    // A stale peer in ordinary discovery must not see a 5 ms request.
    if (!wait_pin(RX, true, 1000)) goto failed;
    reverse_stage = 3;
    gpio_put(TX, 0);
    busy_wait_us_32(REVERSE_GUARD_US);
    gpio_set_dir(TX, GPIO_IN);
    gpio_pull_down(TX);
    if (!wait_pin(RX, false, REVERSE_TIMEOUT_US)) goto failed;
    // SLAVE has acknowledged the release request with an active LOW.
    // Give it time to detach both pads before taking ownership.
    busy_wait_us_32(REVERSE_GUARD_US);
    gpio_disable_pulls(RX);
    for (unsigned i = 0; i < 3; ++i)
        if (mask & (1u << i)) sio_output(lane_pins[i], false);
    sio_output(RX, false);
    busy_wait_us_32(REVERSE_GUARD_US);
    reverse_stage = 4;
    if (!wait_pin(TX, false, REVERSE_TIMEOUT_US)) goto failed;
    gpio_put(RX, 1);
    if (!wait_pin(TX, true, REVERSE_TIMEOUT_US)) goto failed;
    reverse_stage = 5;
    gpio_put(RX, 0);
    if (!wait_pin(TX, false, REVERSE_TIMEOUT_US)) goto failed;
    pio_sm_config tc = wide_tx_config();
    pio_sm_config rc = ext_uart_rx_program_get_default_config(rx_offset);
    const unsigned r = TX;
    const unsigned to = tx2_offset, ro = rx_offset;
    wide_config(&tc, true);
    sm_config_set_in_pins(&rc, r);
    sm_config_set_jmp_pin(&rc, r);
#else
    // Drain ACK before detaching PIO. Drive old TX low via SIO while
    // waiting for the release request, so no weak pull-up is required.
    release_bus();
    gpio_pull_down(RX);
    sio_output(TX, false);
    for (unsigned i = 0; i < 3; ++i)
        if (mask & (1u << i)) sio_output(lane_pins[i], false);
    reverse_stage = 2;
    if (!wait_pin(RX, true, REVERSE_TIMEOUT_US)) goto failed;
    gpio_put(TX, 1);
    reverse_stage = 3;
    if (!wait_pin(RX, false, REVERSE_TIMEOUT_US)) goto failed;
    gpio_put(TX, 0);
    for (unsigned i = 0; i < 3; ++i) gpio_set_dir(lane_pins[i], GPIO_IN);
    gpio_set_dir(TX, GPIO_IN);
    gpio_pull_down(TX);
    for (unsigned i = 0; i < 3; ++i)
        if (mask & (1u << i)) gpio_pull_down(lane_pins[i]);
    // The HOST has released EXT18 before issuing the new request on EXT8.
    // Wait for a low preamble, then a high held by its new TX.
    reverse_stage = 4;
    if (!wait_pin(TX, false, REVERSE_TIMEOUT_US) ||
        !wait_pin(TX, true, REVERSE_TIMEOUT_US)) goto failed;
    busy_wait_us_32(16);
    if (!gpio_get(TX)) goto failed;
    sio_output(RX, true);
    reverse_stage = 5;
    if (!wait_pin(TX, false, REVERSE_TIMEOUT_US)) goto failed;
    gpio_put(RX, 0);
    pio_sm_config tc = ext_uart_tx_program_get_default_config(tx_offset);
    pio_sm_config rc = wide_rx_config();
    const unsigned t = RX;
    const unsigned to = tx_offset, ro = rx2_offset;
    sm_config_set_out_pins(&tc, t, 1);
    sm_config_set_sideset_pins(&tc, t);
    wide_config(&rc, false);
#endif
    reverse_stage = 6;
    if (!set_divider(&tc, tx) || !set_divider(&rc, rx)) goto failed;
    sm_config_set_out_shift(&tc, true, false, 32);
    sm_config_set_fifo_join(&tc, PIO_FIFO_JOIN_TX);
    sm_config_set_in_shift(&rc, true, false, 32);
    sm_config_set_fifo_join(&rc, PIO_FIFO_JOIN_RX);
    if (pio_sm_init(pio0, TX_SM, to, &tc) || pio_sm_init(pio0, RX_SM, ro, &rc)) goto failed;
#if defined(BOARD_M1)
    wide_counter(TX_SM, mask);
    wide_dirs(TX_SM, mask, true);
    pio_sm_set_consecutive_pindirs(pio0, RX_SM, r, 1, false);
#else
    wide_counter(RX_SM, mask);
    pio_sm_set_pins_with_mask(pio0, TX_SM, 0, 1u << t);
    pio_sm_set_consecutive_pindirs(pio0, TX_SM, t, 1, true);
    wide_dirs(RX_SM, mask, false);
#endif
    pio_interrupt_clear(pio0, RX_ERROR_IRQ);
    // SIO transmitters actively low before muxing, same as stage 10.8.
#if defined(BOARD_M1)
    wide_mux(mask);
    pio_sm_set_enabled(pio0, TX_SM, true);
    pio_gpio_init(pio0, r);
#else
    pio_gpio_init(pio0, t);
    pio_sm_set_enabled(pio0, TX_SM, true);
    wide_mux(mask);
#endif
    pio_sm_set_enabled(pio0, RX_SM, true);
    tx_baud = tx;
    rx_baud = rx;
    lane_mask = mask;
    lane_width = EXT_LANE_WIDTH(mask);
    reversed = pio_active = true;
#if defined(BOARD_M1)
    busy_wait_us_32(2000); // allow SLAVE to arm RX after the low transition
#endif
    reverse_stage = 7;
    return true;
failed:
    ext_sio_idle();
    return false;
}
bool ext_sio_pending(void) {
#if defined(BOARD_M2)
    // After a reset or a reversed session, do not interpret a floating
    // HIGH as discovery. HOST actively supplies a LOW preamble first.
    if (!gpio_get(RX)) { discovery_armed = true; return false; }
    return discovery_armed;
#else
    return gpio_get(RX);
#endif
}
static inline void wait_until(uint32_t deadline) {
    while ((int32_t)(time_us_32() - deadline) < 0) tight_loop_contents();
}
bool ext_sio_send(void *unused, uint8_t value) {
    (void)unused;
    if (pio_active) {
        uint32_t start = time_us_32();
        while (pio_sm_is_tx_fifo_full(pio0, TX_SM)) {
            if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) return false;
            tight_loop_contents();
        }
#if defined(BOARD_M1)
        if (lane_mask && reversed) {
#else
        if (lane_mask && !reversed) {
#endif
            pio_sm_put(pio0, TX_SM, pair_program ? (uint8_t)~value :
                ext_lane_pack[lane_mask-1u][(uint8_t)~value]);
        } else pio_sm_put(pio0, TX_SM, (uint8_t)~value);
        return true;
    }
    // At asymmetric rates a fast reply could start before the slow peer
    // finishes transmitting its stop bits. Guard direction changes, not
    // every byte, with a delay independent of the newly selected rate.
    if (turnaround_period) {
        busy_wait_us_32(2u * turnaround_period + TURNAROUND_MARGIN_US);
        turnaround_period = 0;
    }
    const uint32_t bit_us = EXT_WIRE_BASE_BIT_US;
    busy_wait_us_32(3u * bit_us);
    uint32_t irq = save_and_disable_interrupts();
    uint32_t at = time_us_32();
    gpio_put(TX, 1); // inverted start bit
    for (unsigned i = 0; i < 8; ++i) {
        at += bit_us; wait_until(at);
        gpio_put(TX, !(value & 1u)); value >>= 1;
    }
    at += bit_us; wait_until(at);
    gpio_put(TX, 0); // two stop bits, also allow time for the peer's CRC
    wait_until(at + 2u * bit_us);
    restore_interrupts(irq);
    return true;
}
static uint8_t rx_error;
unsigned ext_sio_rx_error(void) { return rx_error; }
bool ext_sio_receive(void *unused, uint8_t *value) {
    (void)unused;
    rx_error = 0;
    uint32_t start = time_us_32();
    if (pio_active) {
        for (;;) {
            if (pio_interrupt_get(pio0, RX_ERROR_IRQ)) { rx_error = 2; return false; }
            if (pio0->fdebug & (1u << (PIO_FDEBUG_RXSTALL_LSB + RX_SM))) {
                rx_error = 3; return false;
            }
            if (!pio_sm_is_rx_fifo_empty(pio0, RX_SM)) {
                uint32_t word = pio_sm_get(pio0, RX_SM);
#if defined(BOARD_M1)
                if (lane_mask && !reversed) {
#else
                if (lane_mask && reversed) {
#endif
                    if (pair_program) {
                        if (word >> 30) { rx_error = 2; return false; } // stop
                        *value = (uint8_t)~(word >> 22);
                        return true;
                    }
                    unsigned decoded = ext_lane_unpack(lane_mask, lane_width, word);
                    if (decoded > 255u) { rx_error = 4; return false; } // padding
                    *value = (uint8_t)~decoded;
                    return true;
                }
                *value = (uint8_t)~(word >> 24);
                return true;
            }
            if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) { rx_error = 1; return false; }
            tight_loop_contents();
        }
    }
    while (!gpio_get(RX)) {
        if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) { rx_error = 1; return false; }
        tight_loop_contents();
    }
    uint32_t irq = save_and_disable_interrupts();
    const uint32_t bit_us = EXT_WIRE_BASE_BIT_US;
    uint32_t at = time_us_32() + bit_us / 2u;
    wait_until(at);
    if (!gpio_get(RX)) { restore_interrupts(irq); rx_error = 2; return false; }
    uint8_t result = 0;
    for (unsigned i = 0; i < 8; ++i) {
        at += bit_us; wait_until(at);
        result |= (uint8_t)(!gpio_get(RX)) << i;
    }
    at += bit_us; wait_until(at);
    bool ok = !gpio_get(RX);
    restore_interrupts(irq);
    if (ok) { *value = result; turnaround_period = bit_us; }
    else rx_error = 2;
    return ok;
}

/* A valid start/data byte cannot hold the line high for 5 ms at 9600 baud.
 * The four-phase level handshake therefore cannot be mistaken for a byte.
 * Failure releases outputs. Success keeps the default TX low for discovery. */
enum { LEVEL_TIMEOUT_US = 200000, LEVEL_QUALIFY_US = 5000, LEVEL_LOW_US = 500 };
static bool wait_level(bool high) {
    uint32_t start = time_us_32();
    while (gpio_get(RX) != high) {
        if ((uint32_t)(time_us_32() - start) >= LEVEL_TIMEOUT_US) return false;
        tight_loop_contents();
    }
    return true;
}
ext_level_result ext_sio_probe_host(void) {
    discovery_rate();
    gpio_put(TX, 0);
    gpio_set_dir(TX, GPIO_OUT);
    busy_wait_us_32(LEVEL_LOW_US);
    gpio_put(TX, 1);
    // SLAVE actively presents LOW before its ACK; the idle pull-down
    // is not assumed to read LOW on a disconnected/floating input.
    bool ack = wait_level(false) && wait_level(true);
    gpio_put(TX, 0);
    if (!ack) { ext_sio_idle(); return EXT_LEVEL_NONE; }
    if (!wait_level(false)) { ext_sio_idle(); return EXT_LEVEL_PARTIAL; }
#ifndef RPC_FIXED_BOD
    // Adaptive mode starts with SIO serial. Fixed mode goes straight to
    // PIO and uses the guard already present in ext_sio_set_baud().
    busy_wait_us_32(2000);
#endif
    return EXT_LEVEL_OK;
}
ext_level_result ext_sio_probe_slave(void) {
    discovery_rate();
    if (!gpio_get(RX)) return EXT_LEVEL_NONE;
    uint32_t start = time_us_32();
    while ((uint32_t)(time_us_32() - start) < LEVEL_QUALIFY_US) {
        if (!gpio_get(RX)) return EXT_LEVEL_NONE;
        tight_loop_contents();
    }
    gpio_put(TX, 0);
    gpio_set_dir(TX, GPIO_OUT);
    busy_wait_us_32(LEVEL_LOW_US);
    gpio_put(TX, 1);
    bool released = wait_level(false);
    gpio_put(TX, 0);
    if (!released) ext_sio_idle();
    return released ? EXT_LEVEL_OK : EXT_LEVEL_PARTIAL;
}
void ext_sio_led(unsigned code) {
    const uint32_t phase = (time_us_32() / 1000u) % 2000u;
    gpio_put(PICO_DEFAULT_LED_PIN,
        code == 0 || (phase < code * 300u && phase % 300u < 120u));
}
