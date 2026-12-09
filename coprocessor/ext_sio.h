#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifndef RPC_HOST_DMA_TX
#define RPC_HOST_DMA_TX 0
#endif
#ifndef EXT_WIDE_TRAIN_TEST
#define EXT_WIDE_TRAIN_TEST 0
#endif
/* Historical file name; transport is PIO-only, directions are permanent. */
typedef struct {
    uint32_t baud;
    uint8_t mask, masks[3], return_mask;
#if EXT_WIDE_TRAIN_TEST
    uint16_t wide_offered, wide_accepted, wide_conflict;
    uint8_t wide_stage; /* last attempted training stage, including fallback */
#endif
} ext_link_config;
#if EXT_WIDE_TRAIN_TEST
/* Stage numbers fit the high five bits of the bench BUILD options byte. */
enum { WIDE_STAGE_NONE, WIDE_STAGE_SELECT, WIDE_STAGE_OFFER,
       WIDE_STAGE_ECHO, WIDE_STAGE_VALIDATE, WIDE_STAGE_CONFIG,
       WIDE_STAGE_DATA, WIDE_STAGE_DONE, WIDE_STAGE_FRAMING,
       WIDE_STAGE_RESTORE, WIDE_STAGE_RESULT, WIDE_STAGE_RESULT_CHECK,
       WIDE_STAGE_OK };
unsigned ext_sio_wide_stage(void);
#endif
bool ext_sio_init(void);
/* HOST sends the offered subset of 60/48/32, in descending order,
 * on the supplied physical probe mask (15 for a fresh connection).
 * SLAVE listens at all three rates, selects one and replies to its poll.
 * EXT8 is the forward discovery START; EXT18 is the return START.
 * return_limit limits the detected reverse mask; bit 0 must be present. */
bool ext_sio_discover_host(unsigned offered, unsigned probe_mask, unsigned return_limit, ext_link_config *config);
/* give_up_us: 0 waits for a HOST forever; otherwise false when no HOST
 * discovery has started within that time. */
bool ext_sio_discover_slave(ext_link_config *config, uint32_t give_up_us);
bool ext_sio_send(void *unused, uint8_t value);
#if defined(BOARD_M1) && RPC_HOST_DMA_TX
/* HOST only: DMA a complete RPC request using the active forward mask. */
bool ext_sio_send_request(void *unused, const uint8_t *request, size_t n, uint16_t crc);
#endif
bool ext_sio_receive(void *unused, uint8_t *value);
bool ext_sio_send16(void *unused, uint16_t value);
bool ext_sio_receive16(void *unused, uint16_t *value);
bool ext_sio_send_block_crc(void *unused, const uint8_t *p, size_t n, uint16_t *crc);
bool ext_sio_receive_block(void *unused, uint8_t *p, size_t n);
/* Complete an RPC envelope, including a zero pad on odd wide frames. */
bool ext_sio_finish_tx(void *unused);
bool ext_sio_finish_rx(void *unused);
void ext_sio_idle(void);
unsigned ext_sio_rx_error(void);
void ext_sio_led(unsigned code);
