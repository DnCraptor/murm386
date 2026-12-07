#pragma once
#include <stdbool.h>
#include <stdint.h>
/* EXT bench: default directions for discovery, reversible in PIO. */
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

/* EXT6 is reserved by both standalone bench firmwares. HOST is input;
 * SLAVE drives 0/1 for the probe, 2 releases. Return the local pad readback.
 * Idle releases EXT6 and restores the original one-bit configuration. */
bool ext_sio_lane_sample(void);
bool ext_sio_lane_drive(uint8_t state, bool *high);
/* Reconfigure only the optional S->H direction at the agreed baud. */
bool ext_sio_lane_widen(uint32_t baud);
/* REVERSE is ACKed in the old format, then both peers call this. */
bool ext_sio_can_reverse(void);
bool ext_sio_reverse(void);
/* Last SIO reversal substage, retained across disconnect. */
unsigned ext_sio_reverse_stage(void);

/* Slow GPIO level handshake, independent of serial encoding. */
typedef enum {
    EXT_LEVEL_NONE, EXT_LEVEL_OK, EXT_LEVEL_PARTIAL
} ext_level_result;
ext_level_result ext_sio_probe_host(void);
ext_level_result ext_sio_probe_slave(void);
/* 0 = steady on; 1..6 = repeated groups of short pulses. */
void ext_sio_led(unsigned code);
