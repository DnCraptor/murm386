#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Two-wire EXT bench. TX and RX are fixed for each board. */
bool ext_sio_init(void);
bool ext_sio_pending(void);
bool ext_sio_send(void *unused, uint8_t value);
bool ext_sio_receive(void *unused, uint8_t *value);
void ext_sio_idle(void);
/* Switch from SIO discovery to independent PIO TX/RX rate codes.
 * Idle/discovery drains TX and restores SIO. */
bool ext_sio_set_rate(uint8_t tx_rate, uint8_t rx_rate);
/* Direct nominal baud, for a build with a fixed rate. */
bool ext_sio_set_baud(uint32_t tx, uint32_t rx);

/* Slow GPIO level handshake, independent of serial encoding. */
typedef enum {
    EXT_LEVEL_NONE, EXT_LEVEL_OK, EXT_LEVEL_PARTIAL
} ext_level_result;
ext_level_result ext_sio_probe_host(void);
ext_level_result ext_sio_probe_slave(void);
/* 0 = steady on; 1..6 = repeated groups of short pulses. */
void ext_sio_led(unsigned code);
