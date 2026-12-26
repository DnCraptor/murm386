#ifndef USBSERIAL_H
#define USBSERIAL_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* USB host serial backend for the emulated PC COM port.
 * Active only while the firmware runs in USB_MODE_HOST.
 *
 * Received bytes wait in a ring that the USB interrupt fills. Its default size
 * is small; usbserial_set_rx_buffer() gives it a larger place (a power of two)
 * and drops what it holds.
 */
#define USBSERIAL_RX_BUFFER_SIZE (16u * 1024u)
void usbserial_set_rx_buffer(void *buffer, uint32_t size);

bool usbserial_connected(void);
bool usbserial_read_byte(uint8_t *value);
bool usbserial_rx_waiting(void);        /* from SRAM: bytes that nobody has read */
void usbserial_discard_input(void);
/* The transmitter wants more data; false also until a new speed is set */
bool usbserial_tx_ready(void);
bool usbserial_write_byte(uint8_t value);
void usbserial_set_baudrate(uint32_t baudrate);
void usbserial_task(void);

/* The bridge for the firmware's own network driver (src/netdrv.c). COM1 has no
 * modem meanwhile. The session is over when usbserial_net_link() is false: the
 * bridge was unplugged, or the flasher took it. */
bool usbserial_net_begin(void);
/* COM1 gets the modem back, reset */
void usbserial_net_end(void);
bool usbserial_net_link(void);
/* false until the bridge works at the speed that was set last */
bool usbserial_net_ready(void);
void usbserial_net_set_baudrate(uint32_t baudrate);
/* Received bytes that lie in one piece, and how many of them were used */
uint32_t usbserial_net_rx(const uint8_t **data);
void usbserial_net_rx_done(uint32_t count);
/* Returns how many bytes there was room for */
uint32_t usbserial_net_write(const uint8_t *data, uint32_t len);
void usbserial_modem_reset(void);
/* Milliseconds since the last reset of the modem */
uint32_t usbserial_modem_uptime(void);

/* Exclusive raw access used by the on-device ESP32 ROM flasher. While this
 * session is active the emulated 8250 sees the USB serial transport as
 * disconnected, so guest traffic cannot corrupt the bootloader protocol. */
bool usbserial_program_begin(uint32_t wait_ms);
void usbserial_program_end(void);
bool usbserial_program_set_baudrate(uint32_t baudrate);
bool usbserial_program_set_control_lines(uint8_t line_state);
void usbserial_program_flush_input(void);
bool usbserial_program_write(const uint8_t *data, size_t len, uint32_t timeout_ms);
bool usbserial_program_read_byte(uint8_t *value, uint32_t timeout_ms);
void usbserial_program_delay_ms(uint32_t delay_ms);

#endif /* USBSERIAL_H */
