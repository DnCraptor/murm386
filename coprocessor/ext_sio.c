#include "ext_sio.h"
#include "ext_wire.h"
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/regs/pio.h"
#include "ext_uart.pio.h"
#include "board_config.h"

/* Only J2.8 and J2.18. Direction is fixed; never drive the peer's output. */
#if defined(BOARD_M1)
enum { TX = 22, RX = 17 };
#elif defined(BOARD_M2)
enum { TX = 27, RX = 22 };
#else
#error EXT bench requires M1 or M2
#endif
/* SIO only for the qualified level handshake and slow discovery bytes.
 * PIO0 is reserved for EXT in both standalone test firmwares. */
enum { RX_TIMEOUT_US = 100000, TURNAROUND_MARGIN_US = 8,
       TX_SM = 0, RX_SM = 1, RX_ERROR_IRQ = 0 };
static uint8_t tx_offset, rx_offset, turnaround_period;
static bool pio_active;
static uint32_t tx_baud;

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
    gpio_disable_pulls(TX);
    gpio_put(TX, 0);
    gpio_set_dir(TX, GPIO_OUT);
    pio_sm_claim(pio0, TX_SM);
    pio_sm_claim(pio0, RX_SM);
    int a = pio_add_program(pio0, &ext_uart_tx_program);
    if (a < 0) return false;
    int b = pio_add_program(pio0, &ext_uart_rx_program);
    if (b < 0) return false;
    tx_offset = (uint8_t)a;
    rx_offset = (uint8_t)b;
    return true;
}
void ext_sio_idle(void) {
    if (pio_active) {
        // A queued CLOSE reply must actually leave the pin before changing
        // the mux. FIFO empty alone does NOT mean the last byte is sent.
        uint32_t start = time_us_32();
        while (!pio_sm_is_tx_fifo_empty(pio0, TX_SM)) {
            if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) break;
            tight_loop_contents();
        }
        // At most one byte remains in the shifter (12 bit periods incl.
        // the pull delay). Allow 16 periods plus margin for divider rounding.
        busy_wait_us_32((16000000u + tx_baud - 1u) / tx_baud + 2u);
        pio_sm_set_enabled(pio0, TX_SM, false);
        pio_sm_set_enabled(pio0, RX_SM, false);
        gpio_put(TX, 0);
        gpio_set_function(TX, GPIO_FUNC_SIO);
        gpio_set_function(RX, GPIO_FUNC_SIO);
        pio_active = false;
    }
    gpio_put(TX, 0);
}
bool ext_sio_pending(void) { return gpio_get(RX); }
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
        pio_sm_put(pio0, TX_SM, (uint8_t)~value);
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
bool ext_sio_receive(void *unused, uint8_t *value) {
    (void)unused;
    uint32_t start = time_us_32();
    if (pio_active) {
        for (;;) {
            if (pio_interrupt_get(pio0, RX_ERROR_IRQ) ||
                (pio0->fdebug & (1u << (PIO_FDEBUG_RXSTALL_LSB + RX_SM)))) return false;
            if (!pio_sm_is_rx_fifo_empty(pio0, RX_SM)) {
                *value = (uint8_t)~(pio_sm_get(pio0, RX_SM) >> 24);
                return true;
            }
            if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) return false;
            tight_loop_contents();
        }
    }
    while (!gpio_get(RX)) {
        if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) return false;
        tight_loop_contents();
    }
    uint32_t irq = save_and_disable_interrupts();
    const uint32_t bit_us = EXT_WIRE_BASE_BIT_US;
    uint32_t at = time_us_32() + bit_us / 2u;
    wait_until(at);
    if (!gpio_get(RX)) { restore_interrupts(irq); return false; }
    uint8_t result = 0;
    for (unsigned i = 0; i < 8; ++i) {
        at += bit_us; wait_until(at);
        result |= (uint8_t)(!gpio_get(RX)) << i;
    }
    at += bit_us; wait_until(at);
    bool ok = !gpio_get(RX);
    restore_interrupts(irq);
    if (ok) { *value = result; turnaround_period = bit_us; }
    return ok;
}

/* A valid start/data byte cannot hold the line high for 5 ms at 9600 baud.
 * The four-phase level handshake therefore cannot be mistaken for a byte.
 * Every exit leaves our output low. Neither peer holds the other in reset. */
enum { LEVEL_TIMEOUT_US = 200000, LEVEL_QUALIFY_US = 5000 };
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
    ext_sio_idle();
    if (!wait_level(false)) return EXT_LEVEL_PARTIAL;
    gpio_put(TX, 1);
    bool ack = wait_level(true);
    ext_sio_idle();
    if (!ack) return EXT_LEVEL_NONE;
    if (!wait_level(false)) return EXT_LEVEL_PARTIAL;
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
    gpio_put(TX, 1);
    bool released = wait_level(false);
    ext_sio_idle();
    return released ? EXT_LEVEL_OK : EXT_LEVEL_PARTIAL;
}
void ext_sio_led(unsigned code) {
    const uint32_t phase = (time_us_32() / 1000u) % 2000u;
    gpio_put(PICO_DEFAULT_LED_PIN,
        code == 0 || (phase < code * 300u && phase % 300u < 120u));
}
