#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Historical file name; transport is PIO-only, directions are permanent. */
typedef struct {
    uint32_t baud;
    uint8_t mask, masks[3];
} ext_link_config;
bool ext_sio_init(void);
/* HOST sends the offered subset of 60/48/32, in descending order,
 * on the supplied physical probe mask (15 for a fresh connection).
 * SLAVE listens at all three rates, selects one and replies to its poll.
 * Discovery uses EXT8 as START reference; RPC can use any validated lane. */
bool ext_sio_discover_host(unsigned offered, unsigned probe_mask, ext_link_config *config);
bool ext_sio_discover_slave(ext_link_config *config);
bool ext_sio_send(void *unused, uint8_t value);
bool ext_sio_receive(void *unused, uint8_t *value);
void ext_sio_idle(void);
unsigned ext_sio_rx_error(void);
void ext_sio_led(unsigned code);
