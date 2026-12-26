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
void usbserial_discard_input(void);
/* The transmitter wants more data; false also until a new speed is set */
bool usbserial_tx_ready(void);
bool usbserial_write_byte(uint8_t value);
void usbserial_set_baudrate(uint32_t baudrate);
void usbserial_task(void);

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
