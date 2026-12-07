#include "ext_sio.h"
#include "ext_discovery.h"
#include "ext_lane_codec.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/regs/pio.h"
#include "ext_uart.pio.h"
#include "board_config.h"
#if defined(BOARD_M2)
#include "hardware/dma.h"
#include "hardware/sync.h"
#include "ext_rx_frame.h"
#endif

/* EXT2/4/6/8 are always HOST -> SLAVE, EXT18 always SLAVE -> HOST.
 * No SIO signalling, no direction reversal, no separate clock. */
#if defined(BOARD_M1)
static const uint8_t pins[4]={14,15,16,17};
#else
static const uint8_t pins[4]={20,21,26,27};
#endif
enum { RETURN_PIN=22, TX_SM=0, RX_SM=1, RX_ERROR_IRQ=0,
       RX_TIMEOUT_US=100000, PROBE_BYTE_GAP_US=12,
       POLL_REPLY_GUARD_US=80, REPLY_TIMEOUT_US=800 };
static uint8_t tx_offset, rx_offset, group_offset, rx_error;
static uint8_t mask;
static bool active;
#if defined(BOARD_M1)
static uint32_t tx_words[256]; /* HOST only; no SLAVE buffer growth. */
#else
static uint8_t probe_offset;
static int rx_dma_channel;
static bool rx_dma_running;
static uint32_t rx_consumed;
/* One complete maximum wire request, with no ring alignment loss.
 * SCRATCH_X is separate from the RPC buffers in SCRATCH_Y. The linker
 * still checks that resident scratch + renderer overlay fit below stack1. */
static volatile uint32_t rx_frame[EXT_RX_FRAME_WORDS] __scratch_x("ext_rx_frame") __attribute__((aligned(4)));
_Static_assert(sizeof(rx_frame) == 544u, "maximum DMA request size");

static void rx_dma_stop(void) {
    if (!rx_dma_running) return;
    // SDK cleanup disables EN before ABORT (RP2350-E5), disables this
    // channel's IRQs and acknowledges only this channel's pending bit.
    dma_channel_cleanup((unsigned)rx_dma_channel);
    rx_dma_running = false;
}
static void rx_dma_start(void) {
    const unsigned ch = (unsigned)rx_dma_channel;
    rx_dma_stop();
    dma_channel_hw_addr(ch)->al1_ctrl = DMA_CH0_CTRL_TRIG_READ_ERROR_BITS |
                                       DMA_CH0_CTRL_TRIG_WRITE_ERROR_BITS;
    dma_channel_config c = dma_channel_get_default_config(ch);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
    channel_config_set_read_increment(&c, false);
    channel_config_set_write_increment(&c, true);
    channel_config_set_dreq(&c, pio_get_dreq(pio0, RX_SM, false));
    channel_config_set_irq_quiet(&c, true);
    rx_consumed = 0;
    dma_channel_configure(ch, &c, rx_frame, &pio0->rxf[RX_SM],
                          dma_encode_transfer_count(EXT_RX_FRAME_WORDS), true);
    rx_dma_running = true;
}
/* HOST cannot send its next RPC until it receives this reply. Re-arm
 * once, before sending the first reply byte (also after HELLO). The
 * discovery reply has consumed zero words, so it leaves the DMA armed.
 * Never overwrite an unconsumed word or accept bytes past the frame. */
static bool rx_dma_before_reply(void) {
    if (!rx_consumed) return true;
    dma_channel_hw_t *hw = dma_channel_hw_addr((unsigned)rx_dma_channel);
    uint32_t remaining = hw->transfer_count;
    if ((hw->ctrl_trig & DMA_CH0_CTRL_TRIG_AHB_ERROR_BITS) ||
        !ext_rx_cursor_valid(remaining, rx_consumed)) {
        rx_error = 6; return false;
    }
    if (ext_rx_produced(remaining) != rx_consumed ||
        !pio_sm_is_rx_fifo_empty(pio0, RX_SM)) {
        rx_error = 5; return false;
    }
    rx_dma_start();
    return true;
}
/* Read a committed DMA word. TRANS_COUNT decrements after the write
 * completes. No post-read overrun check is needed: DMA never wraps. */
static inline int rx_dma_get(uint32_t *word) {
    dma_channel_hw_t *hw = dma_channel_hw_addr((unsigned)rx_dma_channel);
    uint32_t remaining = hw->transfer_count;
    if ((hw->ctrl_trig & DMA_CH0_CTRL_TRIG_AHB_ERROR_BITS) ||
        !ext_rx_cursor_valid(remaining, rx_consumed)) {
        rx_error = 6; return -1;
    }
    if (rx_consumed == ext_rx_produced(remaining)) {
        if (!remaining) { rx_error = 5; return -1; }
        return 0;
    }
    __dmb();
    *word = rx_frame[rx_consumed++];
    return 1;
}
#endif
static bool divider(pio_sm_config *c, uint32_t baud) {
    uint32_t d=(uint32_t)(((uint64_t)clock_get_hz(clk_sys)*256u+4ull*baud)/(8ull*baud));
    if(d<256u || d>0xffffffu) return false;
    sm_config_set_clkdiv_int_frac8(c,d>>8,(uint8_t)d);
    return true;
}
static void clear_sm(PIO pio,unsigned sm) {
    pio_sm_set_enabled(pio,sm,false);
    pio_sm_clear_fifos(pio,sm);
    pio->fdebug=1u<<(PIO_FDEBUG_RXSTALL_LSB+sm);
}
static void mux_input(unsigned pin) {
    pio_gpio_init(pio0,pin);
    gpio_pull_down(pin);
}
static void release_outputs(void) {
#if defined(BOARD_M1)
    pio_sm_set_consecutive_pindirs(pio0,TX_SM,pins[0],4,false);
#else
    /* Fixed direction: hold the return lane actively LOW during discovery. */
    pio_sm_set_pins_with_mask(pio0,TX_SM,0,1u<<RETURN_PIN);
    pio_sm_set_consecutive_pindirs(pio0,TX_SM,RETURN_PIN,1,true);
#endif
}
/* All programs and discovery SMs fit in PIO0. SM1 is reserved for RPC
 * but disabled during HOST discovery; SLAVE temporarily claims SM2. */
bool ext_sio_init(void) {
    pio_sm_claim(pio0,TX_SM);
    pio_sm_claim(pio0,RX_SM);
#if defined(BOARD_M2)
    rx_dma_channel = dma_claim_unused_channel(false);
    if (rx_dma_channel < 0) return false;
#endif
    for(unsigned i=0;i<4;++i) mux_input(pins[i]);
    mux_input(RETURN_PIN);
    int tx,rx,group;
#if defined(BOARD_M1)
    tx=pio_add_program(pio0,&ext_group_tx_program);
    group=tx;
#else
    tx=pio_add_program(pio0,&ext_uart_tx_program);
    group=pio_add_program(pio0,&ext_group_rx_program);
    int probe=pio_add_program(pio0,&ext_probe_rx_program);
    if(probe<0) return false;
    probe_offset=(uint8_t)probe;
#endif
    rx=pio_add_program(pio0,&ext_uart_rx_program);
    if(tx<0 || rx<0 || group<0) return false;
    tx_offset=(uint8_t)tx; rx_offset=(uint8_t)rx; group_offset=(uint8_t)group;
    release_outputs();
    return true;
}
static bool arm_narrow_rx(PIO pio,unsigned sm,unsigned offset,unsigned pin,uint32_t baud) {
    pio_sm_config c=ext_uart_rx_program_get_default_config(offset);
    if(!divider(&c,baud)) return false;
    sm_config_set_in_pins(&c,pin);
    sm_config_set_in_shift(&c,true,false,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_RX);
    if(pio_sm_init(pio,sm,offset,&c)) return false;
    pio_sm_set_enabled(pio,sm,true);
    return true;
}
static bool fifo_put(uint32_t word) {
    if(!pio_sm_is_tx_fifo_full(pio0,TX_SM)) {
        pio_sm_put(pio0,TX_SM,word); return true;
    }
    uint32_t start=time_us_32();
    do {
        if(!pio_sm_is_tx_fifo_full(pio0,TX_SM)) {pio_sm_put(pio0,TX_SM,word);return true;}
    } while((uint32_t)(time_us_32()-start)<RX_TIMEOUT_US);
    return false;
}
static bool drain(void) {
    uint32_t start=time_us_32();
    while(!pio_sm_is_tx_fifo_empty(pio0,TX_SM))
        if((uint32_t)(time_us_32()-start)>=RX_TIMEOUT_US) return false;
    /* All rates >=32 MBd; even 12 symbols fit within 1 us. */
    busy_wait_us_32(2);
    return true;
}
void ext_sio_idle(void) {
    if(active) (void)drain();
#if defined(BOARD_M2)
    pio_sm_set_enabled(pio0,RX_SM,false);
    rx_dma_stop();
#endif
    clear_sm(pio0,TX_SM);
    clear_sm(pio0,RX_SM);
    release_outputs();
    active=false; mask=0;
}
#if defined(BOARD_M1)
/* HOST transmitter uses a contiguous nibble in both discovery and RPC.
 * Inactive pads are Hi-Z. The data word contains zeros at unused positions. */
static bool arm_host_tx(uint32_t baud,unsigned lanes,unsigned symbols) {
    pio_sm_config c=ext_group_tx_program_get_default_config(tx_offset);
    if(!divider(&c,baud)) return false;
    pio_sm_set_enabled(pio0,TX_SM,false);
    /* Keep the already driven pins LOW through divider changes. */
    sm_config_set_out_pins(&c,pins[0],4);
    sm_config_set_set_pins(&c,pins[0],4);
    sm_config_set_out_shift(&c,true,false,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_TX);
    if(pio_sm_init(pio0,TX_SM,tx_offset,&c)) return false;
    pio0->instr_mem[tx_offset+2]=pio_encode_set(pio_pins,lanes)|pio_encode_delay(7);
    pio_sm_exec_wait_blocking(pio0,TX_SM,pio_encode_set(pio_y,symbols-1));
    pio_sm_set_pins_with_mask(pio0,TX_SM,0,15u<<pins[0]);
    pio_sm_set_pindirs_with_mask(pio0,TX_SM,lanes<<pins[0],15u<<pins[0]);
    pio_sm_set_enabled(pio0,TX_SM,true);
    return true;
}
/* A probe byte is deliberately spaced: SLAVE's three listeners deliver
 * three FIFO words each, which software can validate between bytes. */
static bool broadcast_pattern(unsigned rate,unsigned lanes,bool poll) {
    if(!arm_host_tx(ext_discovery_baud(rate),lanes,8)) return false;
    const unsigned repeats=poll ? 1u : EXT_PROBE_REPEATS;
    for(unsigned repeat=0;repeat<repeats;++repeat)
        for(unsigned i=0;i<EXT_PROBE_BYTES;++i) {
            uint8_t value=poll ? ext_poll_byte(rate,i) : ext_probe_byte(rate,i);
            if(!fifo_put(ext_lane_broadcast((uint8_t)~value)) || !drain()) return false;
            busy_wait_us_32(PROBE_BYTE_GAP_US);
        }
    return true;
}
bool ext_sio_discover_host(unsigned offered,unsigned probe_mask,ext_link_config *cfg) {
    ext_sio_idle();
    /* One SM broadcasts every offer; no receiver is active yet. */
    for(unsigned r=0;r<3;++r)
        if((offered&(1u<<r)) && !broadcast_pattern(r,probe_mask,false)) goto fail;
    /* A rate-coded poll tells SLAVE the HOST is about to listen at that
     * baud. SLAVE answers only the winning rate, after a short guard. */
    for(unsigned r=0;r<3;++r) if(offered&(1u<<r)) {
        if(!broadcast_pattern(r,probe_mask,true) ||
           !arm_narrow_rx(pio0,TX_SM,rx_offset,RETURN_PIN,ext_discovery_baud(r))) goto fail;
        uint8_t reply[8],pos=0;
        uint32_t start=time_us_32();
        while((uint32_t)(time_us_32()-start)<REPLY_TIMEOUT_US) {
            if(pio_sm_is_rx_fifo_empty(pio0,TX_SM)) continue;
            uint32_t word=pio_sm_get(pio0,TX_SM);
            if(word>>31) {pos=0;continue;}
            uint8_t v=(uint8_t)~(word>>23);
            if(!pos && v!=0xc3) continue;
            reply[pos++]=v;
            if(pos!=8) continue;
            pos=0;
            if(!ext_discovery_valid(reply,r,offered) ||
               ((reply[2]|reply[3]|reply[4])&~probe_mask)) continue;
            cfg->baud=ext_discovery_baud(r); cfg->mask=reply[2+r];
            for(unsigned i=0;i<3;++i) cfg->masks[i]=reply[2+i];
            clear_sm(pio0,TX_SM);
            for(unsigned i=0;i<256;++i) tx_words[i]=ext_lane_pack(cfg->mask,(uint8_t)~i);
            if(!arm_narrow_rx(pio0,RX_SM,rx_offset,RETURN_PIN,cfg->baud) ||
               !arm_host_tx(cfg->baud,cfg->mask,ext_symbols(cfg->mask))) goto fail;
            mask=cfg->mask; active=true;
            return true;
        }
        clear_sm(pio0,TX_SM);
    }
fail:
    ext_sio_idle(); return false;
}
#else
static bool arm_slave_tx(uint32_t baud) {
    pio_sm_config c=ext_uart_tx_program_get_default_config(tx_offset);
    if(!divider(&c,baud)) return false;
    sm_config_set_out_pins(&c,RETURN_PIN,1);
    sm_config_set_sideset_pins(&c,RETURN_PIN);
    sm_config_set_out_shift(&c,true,false,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_TX);
    if(pio_sm_init(pio0,TX_SM,tx_offset,&c)) return false;
    pio_sm_set_pins_with_mask(pio0,TX_SM,0,1u<<RETURN_PIN);
    pio_sm_set_consecutive_pindirs(pio0,TX_SM,RETURN_PIN,1,true);
    pio_sm_set_enabled(pio0,TX_SM,true);
    return true;
}
static bool arm_slave_rx(uint32_t baud,unsigned lanes) {
    unsigned ref=pins[31u-__builtin_clz(lanes)];
    pio_interrupt_clear(pio0,RX_ERROR_IRQ);
    if(ext_width(lanes)==1) return arm_narrow_rx(pio0,RX_SM,rx_offset,ref,baud);
    pio_sm_config c=ext_group_rx_program_get_default_config(group_offset);
    if(!divider(&c,baud)) return false;
    sm_config_set_in_pins(&c,20);
    sm_config_set_jmp_pin(&c,ref);
    sm_config_set_in_shift(&c,true,false,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_RX);
    if(pio_sm_init(pio0,RX_SM,group_offset,&c)) return false;
    pio0->instr_mem[group_offset]=pio_encode_wait_pin(true,ref-20);
    pio0->instr_mem[group_offset+8]=pio_encode_wait_pin(false,ref-20);
    pio_sm_exec_wait_blocking(pio0,RX_SM,pio_encode_set(pio_y,ext_symbols(lanes)-1));
    pio_interrupt_clear(pio0,RX_ERROR_IRQ);
    pio_sm_set_enabled(pio0,RX_SM,true);
    return true;
}
static bool arm_probe_rx(unsigned sm,unsigned rate) {
    pio_sm_config c=ext_probe_rx_program_get_default_config(probe_offset);
    if(!divider(&c,ext_discovery_baud(rate))) return false;
    sm_config_set_in_pins(&c,20);
    sm_config_set_in_shift(&c,true,true,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_RX);
    if(pio_sm_init(pio0,sm,probe_offset,&c)) return false;
    pio_sm_set_enabled(pio0,sm,true);
    return true;
}
/* Do not accept the tail of a sweep that was already in progress when
 * this peer booted or left RPC. Three PIO listeners drain/discard until
 * a common quiet interval, then start all decoders from empty FIFOs. */
static bool wait_probe_quiet(void) {
    uint32_t last=time_us_32();
    while(!ext_discovery_quiet(time_us_32(),last)) {
        for(unsigned r=0;r<3;++r) {
            if(pio0->fdebug&(1u<<(PIO_FDEBUG_RXSTALL_LSB+r))) {
                if(!arm_probe_rx(r,r)) return false;
                last=time_us_32();
            }
            while(!pio_sm_is_rx_fifo_empty(pio0,r)) {
                (void)pio_sm_get(pio0,r);
                last=time_us_32();
            }
        }
    }
    for(unsigned r=0;r<3;++r) if(!arm_probe_rx(r,r)) return false;
    return true;
}
bool ext_sio_discover_slave(ext_link_config *cfg) {
    ext_sio_idle();
    pio_sm_claim(pio0,2);
    bool ok=false;
    uint8_t pos[3][4]={{0}}, poll_pos[3][4]={{0}}, hits[3][4]={{0}}, masks[3]={0};
    uint32_t words[3][3];
    uint8_t counts[3]={0};
    for(unsigned r=0;r<3;++r) if(!arm_probe_rx(r,r)) goto done;
    if(!wait_probe_quiet()) goto done;
    /* One RX SM per baud. Each frame samples the entire GP20..27
     * window, not one SM per pad. EXT8 is the discovery START reference. */
    bool started=false;
    uint32_t last_probe=0,led_at=time_us_32();
    for(;;) {
        uint32_t now=time_us_32();
        if(started && ext_discovery_quiet(now,last_probe)) {
            started=false;
            for(unsigned r=0;r<3;++r) {
                masks[r]=counts[r]=0;
                for(unsigned j=0;j<4;++j) pos[r][j]=poll_pos[r][j]=hits[r][j]=0;
                if(!arm_probe_rx(r,r)) goto done;
            }
        }
        for(unsigned r=0;r<3;++r) {
            if(pio0->fdebug&(1u<<(PIO_FDEBUG_RXSTALL_LSB+r))) {
                counts[r]=0;
                ext_discovery_restart_probe(masks[r],pos[r],poll_pos[r],hits[r]);
                if(!arm_probe_rx(r,r)) goto done;
                continue;
            }
            while(!pio_sm_is_rx_fifo_empty(pio0,r)) {
                words[r][counts[r]++]=pio_sm_get(pio0,r);
                if(counts[r]!=3) continue;
                counts[r]=0;
                unsigned poll_mask=0;
                for(unsigned lane=0;lane<4;++lane) {
                    uint32_t word=ext_probe_lane_word(words[r],pins[lane]-20u);
                    if(ext_probe_feed(r,&pos[r][lane],word)) {
                        started=true; last_probe=time_us_32();
                        if(hits[r][lane]<EXT_PROBE_REQUIRED && ++hits[r][lane]==EXT_PROBE_REQUIRED)
                            masks[r]|=1u<<lane;
                    }
                    if(ext_poll_feed(r,&poll_pos[r][lane],word)) poll_mask|=1u<<lane;
                }
                /* Polling takes place after all offers. Select exactly once,
                 * only on a poll for the best previously measured rate. */
                if(started && (poll_mask&masks[r]) && ext_discovery_best(masks)==r) {
                    cfg->baud=ext_discovery_baud(r); cfg->mask=masks[r];
                    for(unsigned i=0;i<3;++i) cfg->masks[i]=masks[i];
                    ok=true; goto done;
                }
            }
        }
        if((uint32_t)(now-led_at)>=1000) {ext_sio_led(1);led_at=now;}
    }
done:
    for(unsigned r=0;r<3;++r) clear_sm(pio0,r);
    pio_sm_unclaim(pio0,2);
    if(!ok) return false;
    if(!arm_slave_rx(cfg->baud,cfg->mask) || !arm_slave_tx(cfg->baud)) goto fail;
    // Start draining RX before advertising the selected configuration.
    // DMA remains armed through HELLO, dispatch, replies and idle periods.
    rx_dma_start();
    mask=cfg->mask; active=true;
    uint8_t reply[8];
    ext_discovery_reply(reply,cfg->masks,ext_discovery_best(cfg->masks));
    /* HOST still has to finish its final probe gap and change SM0 to RX. */
    busy_wait_us_32(POLL_REPLY_GUARD_US);
    for(unsigned i=0;i<8;++i) if(!ext_sio_send(NULL,reply[i])) goto fail;
    if(!drain()) goto fail;
    return true;
fail:
    ext_sio_idle(); return false;
}
#endif
bool ext_sio_send(void *unused,uint8_t value) {
    (void)unused;
#if defined(BOARD_M1)
    return active && fifo_put(tx_words[value]);
#else
    return active && rx_dma_before_reply() && fifo_put((uint8_t)~value);
#endif
}
unsigned ext_sio_rx_error(void){return rx_error;}
bool ext_sio_receive(void *unused,uint8_t *value) {
    (void)unused; rx_error=0;
    if(!active) {rx_error=1;return false;}
    uint32_t start=0;
    bool waiting=false;
    for(;;) {
#if defined(BOARD_M2)
        if(pio_interrupt_get(pio0,RX_ERROR_IRQ)) {rx_error=2;return false;}
#endif
        if(pio0->fdebug&(1u<<(PIO_FDEBUG_RXSTALL_LSB+RX_SM))) {rx_error=3;return false;}
        uint32_t word;
#if defined(BOARD_M2)
        int got = rx_dma_get(&word);
        if (got < 0) return false;
        if (got > 0) {
#else
        if (!pio_sm_is_rx_fifo_empty(pio0,RX_SM)) {
            word = pio_sm_get(pio0,RX_SM);
#endif
#if defined(BOARD_M2)
            if(mask&(mask-1u)) {
                unsigned v=ext_lane_unpack(mask,word);
                if(v>255u) {rx_error=4;return false;}
                *value=(uint8_t)~v;return true;
            }
#endif
            if(word>>31) {rx_error=2;return false;}
            *value=(uint8_t)~(word>>23);return true;
        }
        if(!waiting) {waiting=true;start=time_us_32();}
        else if((uint32_t)(time_us_32()-start)>=RX_TIMEOUT_US) {rx_error=1;return false;}
    }
}
void ext_sio_led(unsigned code) {
    uint32_t phase=(time_us_32()/1000u)%2000u;
    gpio_put(PICO_DEFAULT_LED_PIN,code==0 || (phase<code*300u && phase%300u<120u));
}
