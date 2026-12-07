#include "ext_sio.h"
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "board_config.h"

/* Only J2.8 and J2.18. Direction is fixed; never drive the peer's output. */
#if defined(BOARD_M1)
enum { TX = 22, RX = 17 };
#elif defined(BOARD_M2)
enum { TX = 27, RX = 22 };
#else
#error EXT bench requires M1 or M2
#endif
/* Inverted 8N2, idle low. The input pull-down makes an unplugged link idle.
 * Slow initial bench: 104 us per bit, no dependence on clk_sys. */
enum { BIT_US = 104, RX_TIMEOUT_US = 100000 };

bool ext_sio_init(void) {
    gpio_init(RX);
    gpio_set_dir(RX, GPIO_IN);
    gpio_pull_down(RX);
    gpio_init(TX);
    gpio_disable_pulls(TX);
    gpio_put(TX, 0);
    gpio_set_dir(TX, GPIO_OUT);
    return true;
}
void ext_sio_idle(void) { gpio_put(TX, 0); }
bool ext_sio_pending(void) { return gpio_get(RX); }
static inline void wait_until(uint32_t deadline) {
    while ((int32_t)(time_us_32() - deadline) < 0) tight_loop_contents();
}
bool ext_sio_send(void *unused, uint8_t value) {
    (void)unused;
    // A receiver returns at the first stop-bit centre, before the peer's
    // transmitter has finished both stop bits. Allow turnaround first.
    busy_wait_us_32(3u * BIT_US);
    uint32_t irq = save_and_disable_interrupts();
    uint32_t at = time_us_32();
    gpio_put(TX, 1); // inverted start bit
    for (unsigned i = 0; i < 8; ++i) {
        at += BIT_US; wait_until(at);
        gpio_put(TX, !(value & 1u)); value >>= 1;
    }
    at += BIT_US; wait_until(at);
    gpio_put(TX, 0); // two stop bits, also allow time for the peer's CRC
    wait_until(at + 2u * BIT_US);
    restore_interrupts(irq);
    return true;
}
bool ext_sio_receive(void *unused, uint8_t *value) {
    (void)unused;
    uint32_t start = time_us_32();
    while (!gpio_get(RX)) {
        if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) return false;
        tight_loop_contents();
    }
    uint32_t irq = save_and_disable_interrupts();
    uint32_t at = time_us_32() + BIT_US / 2u;
    wait_until(at);
    if (!gpio_get(RX)) { restore_interrupts(irq); return false; }
    uint8_t result = 0;
    for (unsigned i = 0; i < 8; ++i) {
        at += BIT_US; wait_until(at);
        result |= (uint8_t)(!gpio_get(RX)) << i;
    }
    at += BIT_US; wait_until(at);
    bool ok = !gpio_get(RX);
    restore_interrupts(irq);
    if (ok) *value = result;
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
    ext_sio_idle();
    if (!wait_level(false)) return EXT_LEVEL_PARTIAL;
    gpio_put(TX, 1);
    bool ack = wait_level(true);
    ext_sio_idle();
    if (!ack) return EXT_LEVEL_NONE;
    if (!wait_level(false)) return EXT_LEVEL_PARTIAL;
    // Let the slave enter the serial receive loop before the first byte.
    busy_wait_us_32(2000);
    return EXT_LEVEL_OK;
}
ext_level_result ext_sio_probe_slave(void) {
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
