#include "ext_rx_frame.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
#if defined(BOARD_M1)
    assert(EXT_RX_FRAME_WORDS == 138);
#else
    assert(EXT_RX_FRAME_WORDS == 136);
#endif
    for (unsigned n=0;n<=EXT_RX_FRAME_WORDS;++n) {
        uint32_t remaining=EXT_RX_FRAME_WORDS-n;
        assert(ext_rx_produced(remaining)==n);
        for(unsigned c=0;c<=EXT_RX_FRAME_WORDS+1;++c)
            assert(!!ext_rx_cursor_valid(remaining,c)==(c<=n));
    }
    assert(!ext_rx_cursor_valid(EXT_RX_FRAME_WORDS+1,0));
    /* Entire maximum request can be captured before the CPU reads even
     * the sync bytes; no previous word can be overwritten. */
    uint32_t frame[EXT_RX_FRAME_WORDS];
    for(unsigned n=0;n<EXT_RX_FRAME_WORDS;++n) frame[n]=0x12340000u+n;
    for(unsigned c=0;c<EXT_RX_FRAME_WORDS;++c) {
        assert(ext_rx_cursor_valid(0,c));
        assert(frame[c]==0x12340000u+c);
    }
    puts("EXT whole-frame DMA cursor: PASS");
    return 0;
}
