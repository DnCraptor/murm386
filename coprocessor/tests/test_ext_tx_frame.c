#include "ext_tx_frame.h"
#include "ext_lane_codec.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    uint32_t table[256], words[EXT_TX_REQUEST_WORDS + 2];
    uint8_t request[EXT_RPC_FRAME];
    for (unsigned mask = 1; mask < 16; ++mask) {
        for (unsigned i = 0; i < 256; ++i)
            table[i] = ext_lane_pack(mask, (uint8_t)~i);
        for (unsigned length = 0; length <= EXT_RPC_PAYLOAD; ++length) {
            size_t n = length + EXT_RPC_HEADER;
            ext_rpc_header(request, 0x15, length, (uint8_t)mask, EXT_RPC_EXPECT, 0);
            uint16_t crc = 0xffff;
            for (size_t i = 0; i < n; ++i) {
                if (i >= EXT_RPC_HEADER) request[i] = (uint8_t)(i * 73u + length);
                crc = ext_wire_crc_byte(crc, request[i]);
            }
            for (size_t i = 0; i < EXT_TX_REQUEST_WORDS + 2; ++i) words[i] = 0xdeadbeefu;
            assert(ext_tx_request_words(words + 1, table, request, n, crc) == n + 4);
            assert(words[0] == 0xdeadbeefu && words[n + 5] == 0xdeadbeefu);
            assert(words[1] == table[EXT_WIRE_SYNC0] && words[2] == table[EXT_WIRE_SYNC1]);
            for (size_t i = 0; i < n; ++i) assert(words[3 + i] == table[request[i]]);
            assert(words[n + 3] == table[(uint8_t)crc] && words[n + 4] == table[crc >> 8]);
        }
        assert(!ext_tx_request_words(words + 1, table, request, 3, 0));
        assert(!ext_tx_request_words(words + 1, table, request, EXT_RPC_FRAME + 1, 0));
    }
    puts("HOST DMA request encoding: 15 masks x 129 payload lengths OK");
}
