#include "pico/stdlib.h"
#include "board_config.h"
#include "ext_sio.h"
#include "ext_wire.h"
#include "svga_rpc.h"

static ext_wire_buffers buffers;
static const ext_wire_io io = {ext_sio_send, ext_sio_receive};
int main(void) {
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, 1);
    busy_wait_us_32(300000);
    if (!ext_sio_init()) for (;;) ext_sio_led(4);
    uint8_t tag = 0;
    for (;;) {
        ext_level_result level = ext_sio_probe_host();
        unsigned code = level == EXT_LEVEL_NONE ? 1u : 2u;
        if (level == EXT_LEVEL_OK) {
            code = 3;
            if (ext_wire_hello(&io, NULL)) {
                size_t n;
                ext_rpc_header(buffers.request, EXT_FN_GET_INFO, 0, ++tag, EXT_RPC_EXPECT, 0);
                bool ok = ext_wire_host(&io, NULL, &buffers, EXT_RPC_HEADER, &n) &&
                    n == EXT_RPC_HEADER + 7u && buffers.reply[3] == EXT_RPC_RESPONSE &&
                    buffers.reply[4] == EXT_RPC_VERSION && buffers.reply[5] == EXT_RPC_PAYLOAD &&
                    ext_get16(buffers.reply + 6) == 512 && (buffers.reply[10] & EXT_CAP_SVGA);
                code = ok ? 0u : 4u;
            }
        }
        ext_sio_idle();
        // Keep the result visible for a full LED cycle before retrying.
        uint32_t start = time_us_32();
        do {
            ext_sio_led(code);
            busy_wait_us_32(1000);
        } while ((uint32_t)(time_us_32() - start) < 2000000u);
    }
}
