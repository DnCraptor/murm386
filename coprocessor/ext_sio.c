#include "ext_sio.h"
#include "ext_forward_link.h"
#include "ext_lane_codec.h"
#include "ext_return_codec.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/regs/pio.h"
#include "ext_uart.pio.h"
#include "board_config.h"
#include "hardware/dma.h"
#include "hardware/sync.h"
#include "ext_rx_frame.h"
#include "ext_frame16.h"

/* Fixed directions: EXT2/4/6/8/10/12 forward, EXT18/22/24/26 return.
 * No SIO signalling, no direction reversal, no separate clock. */
#if defined(BOARD_M1)
static const uint8_t pins[4]={14,15,16,17};
#else
static const uint8_t pins[4]={20,21,26,27};
#endif
enum { RETURN_PIN=22, TX_SM=0, RX_SM=1, RX_ERROR_IRQ=0,
       RX_TIMEOUT_US=100000, PROBE_BYTE_GAP_US=12,
       POLL_REPLY_GUARD_US=80, REPLY_TIMEOUT_US=1200 };
#if defined(BOARD_M1)
static const uint8_t return_pins[4]={22,26,27,28};
#else
static const uint8_t return_pins[4]={22,10,11,9};
#endif
static uint8_t tx_offset, rx_offset, group_offset, probe_offset, rx_error;
static ext_fwd_mask_t mask, fwd_pool;
static bool package_b;
static uint8_t return_mask;
static bool active;
static uint16_t tx_pending, rx_pending; /* 0 or VALID | byte */
#if defined(BOARD_M1)
#ifdef MURM_EXT_HOST
#define EXT_DATA(name) __attribute__((section(".bss.ext_host_sram." #name)))
#else
#define EXT_DATA(name)
#endif
static const pio_program_t *host_program;
static uint32_t tx_words[256] EXT_DATA(tx_words); /* HOST only. */
#if RPC_HOST_DMA_TX
#include "ext_tx_frame.h"
static uint32_t tx_frame[EXT_TX_REQUEST_WORDS];
static int tx_dma_channel;
_Static_assert(sizeof(tx_frame) == 544u, "maximum DMA request size");
#endif
#else
static const pio_program_t *return_program;
#endif
static int rx_dma_channel;
static bool rx_dma_running;
static uint32_t rx_consumed;
/* One complete maximum wire request, with no ring alignment loss.
 * SCRATCH_X is separate from the RPC buffers in SCRATCH_Y. The linker
 * still checks that resident scratch + renderer overlay fit below stack1. */
#if defined(BOARD_M2)
static volatile uint32_t rx_frame[EXT_RX_FRAME_WORDS] __scratch_x("ext_rx_frame") __attribute__((aligned(4)));
_Static_assert(sizeof(rx_frame) == 544u, "maximum DMA request size");
#else
static volatile uint32_t rx_frame[EXT_RX_FRAME_WORDS] EXT_DATA(rx_frame);
_Static_assert(sizeof(rx_frame) == 552u, "maximum DMA reply size");
#endif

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
/* Stop-and-wait: re-arm once before the first byte of the next outgoing
 * message. The opposite side cannot send its next message until then.
 * Never overwrite an unconsumed word or accept bytes past the frame. */
static bool rx_dma_before_send(void) {
    if (rx_pending) { rx_error = 5; return false; }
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
    pio_sm_set_pindirs_with_mask(pio0,TX_SM,0,(uint32_t)fwd_pool<<14);
#else
    /* Only the mandatory return line remains actively LOW at idle. */
    const uint32_t outputs=EXT_RETURN_PHYS_MASK<<9;
    pio_sm_set_pins_with_mask(pio0,TX_SM,0,outputs);
    pio_sm_set_pindirs_with_mask(pio0,TX_SM,1u<<RETURN_PIN,outputs);
#endif
}
/* All programs and discovery SMs fit in PIO0. SM1 is reserved for RPC
 * but disabled during HOST discovery; SLAVE temporarily claims SM2. */
bool ext_sio_init(void) {
    pio_sm_claim(pio0,TX_SM);
    pio_sm_claim(pio0,RX_SM);
    rx_dma_channel = dma_claim_unused_channel(false);
    if (rx_dma_channel < 0) return false;
#if defined(BOARD_M1) && RPC_HOST_DMA_TX
    tx_dma_channel = dma_claim_unused_channel(false);
    if (tx_dma_channel < 0) {
        dma_channel_unclaim((unsigned)rx_dma_channel);
        return false;
    }
#endif
    package_b = !(*(io_ro_32 *)(SYSINFO_BASE + SYSINFO_PACKAGE_SEL_OFFSET) & 1u);
#if defined(BOARD_M1)
    const enum ext_fwd_role role = EXT_FWD_M1_HOST;
    fwd_pool = ext_fwd_mapped(role,package_b) & EXT_FWD_BENCH;
#else
    const enum ext_fwd_role role = EXT_FWD_M2_TEST_SLAVE;
    fwd_pool = ext_fwd_mapped(role,package_b);
#if defined(BOARD_C0)
    /* GP0 is QMI CS1 on C0, not the temporary M2 EXT10 input.
     * Reserve it even when PSRAM is absent or the probe failed. */
    fwd_pool &= ~EXT_FWD_BIT(EXT_FWD_10);
#endif
#endif
    for(unsigned i=0;i<EXT_FWD_COUNT;++i)
        if(fwd_pool & EXT_FWD_BIT(i)) mux_input((unsigned)ext_fwd_gpio(role,package_b,i));
    for(unsigned i=0;i<4;++i) mux_input(return_pins[i]);
#if defined(BOARD_M2)
    /* Fixed layout permits replacing group+probe (15 words) with the
     * extended receiver while retaining the 11-word return TX slot. */
    int group=pio_add_program_at_offset(pio0,&ext_group_rx_program,0);
    int probe=pio_add_program_at_offset(pio0,&ext_forward_probe_rx_program,9);
    int rx=pio_add_program_at_offset(pio0,&ext_uart_rx_program,15);
#else
    int group=pio_add_program(pio0,&ext_group_rx_program);
    int probe=pio_add_program(pio0,&ext_probe_rx_program);
    int rx=pio_add_program(pio0,&ext_uart_rx_program);
#endif
    if(rx<0 || group<0 || probe<0) return false;
    group_offset=(uint8_t)group; probe_offset=(uint8_t)probe; rx_offset=(uint8_t)rx;
#if defined(BOARD_M1)
    int tx=pio_add_program(pio0,&ext_group_tx_program);
    if(tx<0) return false;
    tx_offset=(uint8_t)tx;host_program=&ext_group_tx_program;
#endif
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
#if defined(BOARD_M1) && RPC_HOST_DMA_TX
    dma_channel_cleanup((unsigned)tx_dma_channel);
#endif
    if(active) (void)drain();
    pio_sm_set_enabled(pio0,RX_SM,false);
    rx_dma_stop();
    clear_sm(pio0,TX_SM);
    clear_sm(pio0,RX_SM);
    release_outputs();
    active=false; mask=return_mask=0;
    tx_pending=rx_pending=0;
}
/* Additional forward-only PIO configurations, no extra SM or DMA channel. */
#include "ext_forward_pio.inl"

/* Legacy receive program and 8-pin window in either direction. */
static bool arm_data_rx(uint32_t baud,unsigned lanes,unsigned base,unsigned ref,unsigned phase) {
    pio_interrupt_clear(pio0,RX_ERROR_IRQ);
#if defined(BOARD_M2)
    if(ext_fwd_extended(lanes)) return arm_forward_wide_rx(baud,lanes,ref,phase);
#else
    (void)phase;
#endif
    if(ext_width(lanes)==1) return arm_narrow_rx(pio0,RX_SM,rx_offset,ref,baud);
    pio_sm_config c=ext_group_rx_program_get_default_config(group_offset);
    if(!divider(&c,baud)) return false;
    sm_config_set_in_pins(&c,base);
    sm_config_set_jmp_pin(&c,ref);
    sm_config_set_in_shift(&c,true,false,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_RX);
    if(pio_sm_init(pio0,RX_SM,group_offset,&c)) return false;
    pio0->instr_mem[group_offset]=pio_encode_wait_pin(true,ref-base);
#if defined(BOARD_M2)
    /* WAIT sees START on the next RX clock edge. Advance the full-width
     * 60 MBd forward sample by one PIO tick to test late-edge sensitivity.
     * Restore the original phase on every other negotiated mode. */
    pio0->instr_mem[group_offset+1]=pio_encode_mov(pio_x,pio_y)|
        pio_encode_delay(baud==60000000u && lanes==15u ? 9u : 10u);
#endif
    pio0->instr_mem[group_offset+8]=pio_encode_wait_pin(false,ref-base);
    pio_sm_exec_wait_blocking(pio0,RX_SM,pio_encode_set(pio_y,ext_frame_symbols(lanes)-1));
    pio_interrupt_clear(pio0,RX_ERROR_IRQ);
    pio_sm_set_enabled(pio0,RX_SM,true);
    return true;
}
static bool arm_probe_rx(unsigned sm,unsigned rate,unsigned base,unsigned ref) {
#if defined(BOARD_M2)
    pio_sm_config c=ext_forward_probe_rx_program_get_default_config(probe_offset);
    sm_config_set_in_pins(&c,0);
    (void)base; (void)ref;
#else
    pio_sm_config c=ext_probe_rx_program_get_default_config(probe_offset);
    sm_config_set_in_pins(&c,base);
#endif
    if(!divider(&c,ext_discovery_baud(rate))) return false;
    sm_config_set_in_shift(&c,true,true,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_RX);
    if(pio_sm_init(pio0,sm,probe_offset,&c)) return false;
#if defined(BOARD_M1)
    pio0->instr_mem[probe_offset]=pio_encode_wait_pin(true,ref-base);
#endif
    pio_sm_set_enabled(pio0,sm,true);
    return true;
}
#if defined(BOARD_M1)
/* HOST RPC transmitter: nibble fast path, or an 8-bit OUT window for
 * pair-framed extended masks. Inactive pads stay Hi-Z. */
static bool arm_host_tx(uint32_t baud,unsigned lanes,unsigned symbols) {
    if(!load_host_program(&ext_group_tx_program)) return false;
    const bool extended=ext_fwd_extended(lanes);
    pio_sm_config c=ext_group_tx_program_get_default_config(tx_offset);
    if(!divider(&c,baud)) return false;
    pio_sm_set_enabled(pio0,TX_SM,false);
    /* Keep the already driven pins LOW through divider changes. */
    sm_config_set_out_pins(&c,pins[0],extended?8:4);
    sm_config_set_set_pins(&c,pins[0],4);
    sm_config_set_out_shift(&c,true,false,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_TX);
    if(pio_sm_init(pio0,TX_SM,tx_offset,&c)) return false;
    pio0->instr_mem[tx_offset+2]=(extended?pio_encode_mov_not(pio_pins,pio_null):
        pio_encode_set(pio_pins,lanes))|pio_encode_delay(7);
    pio0->instr_mem[tx_offset+3]=pio_encode_out(pio_pins,extended?8:4)|pio_encode_delay(6);
    pio0->instr_mem[tx_offset+5]=(extended?pio_encode_mov(pio_pins,pio_null):
        pio_encode_set(pio_pins,0))|pio_encode_delay(7);
    pio_sm_exec_wait_blocking(pio0,TX_SM,pio_encode_set(pio_y,symbols-1));
    pio_sm_set_pins_with_mask(pio0,TX_SM,0,(uint32_t)fwd_pool<<14);
    pio_sm_set_pindirs_with_mask(pio0,TX_SM,(uint32_t)lanes<<14,(uint32_t)fwd_pool<<14);
    pio_sm_set_enabled(pio0,TX_SM,true);
    return true;
}
/* Leave enough time for all three full-GPIO listeners to drain the
 * data and STOP snapshots between bytes. */
static bool broadcast_pattern(unsigned rate,unsigned lanes,bool poll,unsigned phase) {
    if(!arm_host_probe(ext_discovery_baud(rate),lanes)) return false;
    const unsigned repeats=poll ? 1u : EXT_PROBE_REPEATS;
    for(unsigned repeat=0;repeat<repeats;++repeat)
        for(unsigned i=0;i<EXT_PROBE_BYTES;++i) {
            uint8_t value=poll ? ext_fwd_poll_byte(rate,i,phase) : ext_probe_byte(rate,i);
            for(unsigned j=0;j<6;++j) pio_sm_put(pio0,TX_SM,ext_fwd_probe_pair(lanes,value,j));
            pio_sm_set_enabled(pio0,TX_SM,true);
            if(!drain()) return false;
            pio_sm_set_enabled(pio0,TX_SM,false);
            busy_wait_us_32(2u*PROBE_BYTE_GAP_US);
        }
    return true;
}
bool ext_sio_discover_host(unsigned offered,unsigned probe_mask,unsigned return_limit,
        const uint8_t phases[3],ext_link_config *cfg) {
    ext_sio_idle();
    probe_mask &= fwd_pool;
    if(!(probe_mask & EXT_FWD_BIT(EXT_FWD_8))) return false;
    for(unsigned r=0;r<3;++r)
        if((offered&(1u<<r)) && !broadcast_pattern(r,probe_mask,false,0)) goto fail;
    for(unsigned r=0;r<3;++r) if(offered&(1u<<r)) {
        if(phases[r]>=EXT_FWD_PHASE_COUNT || !broadcast_pattern(r,probe_mask,true,phases[r]) ||
           !arm_probe_rx(TX_SM,r,22,RETURN_PIN)) goto fail;
        ext_fwd_return_probe probe={0};
        uint32_t words[3]; unsigned count=0;
        uint32_t start=time_us_32(),last=start;
        bool complete=false;
        while((uint32_t)(time_us_32()-start)<REPLY_TIMEOUT_US) {
            if(pio0->fdebug&(1u<<(PIO_FDEBUG_RXSTALL_LSB+TX_SM))) goto fail;
            if(pio_sm_is_rx_fifo_empty(pio0,TX_SM)) {
                // All repeats are separated by <= 14 us. Do not switch
                // the receiver while the SLAVE is still broadcasting.
                if(ext_fwd_return_detected(&probe) && (uint32_t)(time_us_32()-last)>50u) {complete=true;break;}
                continue;
            }
            last=time_us_32();
            words[count++]=pio_sm_get(pio0,TX_SM);
            if(count!=3) continue;
            count=0;
            for(unsigned lane=0;lane<4;++lane)
                ext_fwd_return_feed(&probe,lane,ext_probe_lane_word(words,return_pins[lane]-22u),
                    ext_fwd_rate_phase(r,phases[r]),offered,probe_mask);
        }
        unsigned back=ext_fwd_return_detected(&probe)&return_limit;
        if(!complete || !(back&1u)) {clear_sm(pio0,TX_SM);continue;}
        const uint8_t *reply=probe.canonical[0];
        cfg->baud=ext_discovery_baud(r);
        cfg->phase=phases[r];
        cfg->return_mask=(uint8_t)back;
        for(unsigned i=0;i<3;++i) cfg->masks[i]=ext_get16(reply+2+2*i);
        cfg->mask=cfg->masks[r];
        clear_sm(pio0,TX_SM);
        if(!ext_fwd_extended(cfg->mask))
            for(unsigned i=0;i<256;++i) tx_words[i]=ext_lane_pack(cfg->mask,(uint8_t)~i);
        if(!arm_data_rx(cfg->baud,back,22,RETURN_PIN,0) ||
           !arm_host_tx(cfg->baud,cfg->mask,ext_fwd_symbols(cfg->mask))) goto fail;
        rx_dma_start();
        mask=cfg->mask;return_mask=cfg->return_mask;active=true;
        uint8_t select[4];ext_return_select(select,back);
        for(unsigned i=0;i<4;++i) if(!ext_sio_send(NULL,select[i])) goto fail;
        return true;
    }
fail:
    ext_sio_idle(); return false;
}
#else
/* Replace only the TX program while both parties are between frames.
 * The three RX programs occupy 21 instruction words, leaving 11 for TX. */
static bool load_return_program(const pio_program_t *program) {
    clear_sm(pio0,TX_SM);
    if(return_program==program) return true;
    if(return_program) pio_remove_program(pio0,return_program,tx_offset);
    return_program=NULL;
    int offset=pio_add_program(pio0,program);
    if(offset<0) return false;
    tx_offset=(uint8_t)offset;return_program=program;
    return true;
}
static bool arm_slave_tx(uint32_t baud,unsigned lanes,bool probe) {
    const pio_program_t *program=probe ? &ext_return_probe_tx_program :
        lanes==1 ? &ext_uart_tx_program : &ext_return_tx_program;
    if(!load_return_program(program)) return false;
    pio_sm_config c=probe ? ext_return_probe_tx_program_get_default_config(tx_offset) :
        lanes==1 ? ext_uart_tx_program_get_default_config(tx_offset) :
        ext_return_tx_program_get_default_config(tx_offset);
    if(!divider(&c,baud)) return false;
    if(!probe && lanes==1) {
        sm_config_set_out_pins(&c,RETURN_PIN,1);
        sm_config_set_sideset_pins(&c,RETURN_PIN);
    } else sm_config_set_out_pins(&c,9,16);
    sm_config_set_out_shift(&c,true,false,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_TX);
    if(pio_sm_init(pio0,TX_SM,tx_offset,&c)) return false;
    if(!probe && lanes!=1) {
        unsigned ns=ext_frame_symbols(lanes);
        // Restore patched instructions when reusing the same program.
        pio0->instr_mem[tx_offset+6]=ns==2 ? pio_encode_jmp(tx_offset+9) : pio_encode_mov(pio_osr,pio_isr);
        pio0->instr_mem[tx_offset+7]=pio_encode_out(pio_pins,16)|pio_encode_delay(ns==3?6:7);
        pio0->instr_mem[tx_offset+8]=ns==3 ? pio_encode_jmp(tx_offset+9) : pio_encode_out(pio_pins,16)|pio_encode_delay(7);
    }
    const uint32_t outputs=EXT_RETURN_PHYS_MASK<<9;
    pio_sm_set_pins_with_mask(pio0,TX_SM,0,outputs);
    pio_sm_set_pindirs_with_mask(pio0,TX_SM,ext_return_tx_pins(lanes)<<9,outputs);
    if(!probe) pio_sm_set_enabled(pio0,TX_SM,true);
    return true;
}
static bool send_return_probe(uint8_t value) {
    // No FIFO starvation inside this byte: queue all six words while
    // disabled, enable and drain, then stop at the idle pull.
    for(unsigned i=0;i<6;++i) if(!fifo_put(ext_return_probe_pair(value,i))) return false;
    pio_sm_set_enabled(pio0,TX_SM,true);
    if(!drain()) return false;
    pio_sm_set_enabled(pio0,TX_SM,false);
    busy_wait_us_32(PROBE_BYTE_GAP_US);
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
                if(!arm_probe_rx(r,r,20,27)) return false;
                last=time_us_32();
            }
            while(!pio_sm_is_rx_fifo_empty(pio0,r)) {
                (void)pio_sm_get(pio0,r);
                last=time_us_32();
            }
        }
    }
    for(unsigned r=0;r<3;++r) if(!arm_probe_rx(r,r,20,27)) return false;
    return true;
}
bool ext_sio_discover_slave(ext_link_config *cfg, uint32_t give_up_us) {
    const uint32_t entered=time_us_32();
    ext_sio_idle();
    restore_forward_rx();
    pio_sm_claim(pio0,2);
    bool ok=false;
    uint8_t pos[3][EXT_FWD_COUNT]={{0}}, poll_pos[3][EXT_FWD_COUNT]={{0}},
            hits[3][EXT_FWD_COUNT]={{0}};
    ext_fwd_mask_t masks[3]={0};
    uint32_t words[3][9];
    uint8_t counts[3]={0};
    for(unsigned r=0;r<3;++r) if(!arm_probe_rx(r,r,20,27)) goto done;
    if(!wait_probe_quiet()) goto done;
    /* One RX SM per baud; nine full GPIO snapshots per UART byte.
     * EXT8 remains the discovery START reference. */
    bool started=false;
    uint32_t last_probe=0,led_at=time_us_32();
    for(;;) {
        uint32_t now=time_us_32();
        if(give_up_us && !started && (uint32_t)(now-entered)>=give_up_us) goto done;
        if(started && ext_discovery_quiet(now,last_probe)) {
            started=false;
            for(unsigned r=0;r<3;++r) {
                masks[r]=counts[r]=0;
                for(unsigned j=0;j<EXT_FWD_COUNT;++j) pos[r][j]=poll_pos[r][j]=hits[r][j]=0;
                if(!arm_probe_rx(r,r,20,27)) goto done;
            }
        }
        for(unsigned r=0;r<3;++r) {
            /* Joined FIFO holds eight words. The ninth (STOP) may
             * stall until the first pop. Drain BEFORE examining RXSTALL;
             * that expected final stall does not invalidate a byte. */
            while(!pio_sm_is_rx_fifo_empty(pio0,r)) {
                words[r][counts[r]++]=pio_sm_get(pio0,r);
                if(counts[r]!=9) continue;
                counts[r]=0;
                unsigned poll_masks[EXT_FWD_PHASE_COUNT]={0};
                for(unsigned lane=0;lane<EXT_FWD_COUNT;++lane) {
                    if(!(fwd_pool & EXT_FWD_BIT(lane))) continue;
                    unsigned pin=(unsigned)ext_fwd_gpio(EXT_FWD_M2_TEST_SLAVE,package_b,lane);
                    uint32_t word=ext_fwd_probe_word(words[r],pin);
                    if(ext_probe_feed(r,&pos[r][lane],word)) {
                        started=true; last_probe=time_us_32();
                        if(hits[r][lane]<EXT_PROBE_REQUIRED && ++hits[r][lane]==EXT_PROBE_REQUIRED)
                            masks[r]|=1u<<lane;
                    }
                    unsigned phase=ext_fwd_poll_feed(r,&poll_pos[r][lane],word);
                    if(phase) poll_masks[phase-1u]|=1u<<lane;
                }
                /* Polling takes place after all offers. Select exactly once,
                 * only on a poll for the best previously measured rate. */
                ext_fwd_mask_t usable[3];
                for(unsigned i=0;i<3;++i) usable[i]=ext_fwd_usable(masks[i]);
                unsigned poll_phases=0;
                for(unsigned p=0;p<EXT_FWD_PHASE_COUNT;++p)
                    if(poll_masks[p]&usable[r]) poll_phases|=1u<<p;
                if(started && poll_phases && !(poll_phases&(poll_phases-1u)) &&
                   ext_fwd_best(usable)==r) {
                    cfg->baud=ext_discovery_baud(r); cfg->mask=usable[r];
                    cfg->phase=(uint8_t)__builtin_ctz(poll_phases);
                    for(unsigned i=0;i<3;++i) cfg->masks[i]=usable[i];
                    ok=true; goto done;
                }
            }
            if(pio0->fdebug&(1u<<(PIO_FDEBUG_RXSTALL_LSB+r))) {
                if(!counts[r]) pio0->fdebug=1u<<(PIO_FDEBUG_RXSTALL_LSB+r);
                else if(counts[r]!=8) {
                    counts[r]=0;
                    for(unsigned j=0;j<EXT_FWD_COUNT;++j) {
                        pos[r][j]=poll_pos[r][j]=0;
                        hits[r][j]=(masks[r]&EXT_FWD_BIT(j))?EXT_PROBE_REQUIRED:0;
                    }
                    if(!arm_probe_rx(r,r,20,27)) goto done;
                }
            }
        }
        if((uint32_t)(now-led_at)>=1000) {ext_sio_led(1);led_at=now;}
    }
done:
    for(unsigned r=0;r<3;++r) clear_sm(pio0,r);
    pio_sm_unclaim(pio0,2);
    if(!ok) return false;
    unsigned ref=(unsigned)ext_fwd_gpio(EXT_FWD_M2_TEST_SLAVE,package_b,
        (cfg->mask & EXT_FWD_BIT(EXT_FWD_8))?EXT_FWD_8:31u-__builtin_clz((unsigned)cfg->mask));
    if(!arm_data_rx(cfg->baud,cfg->mask,20,ref,cfg->phase) || !arm_slave_tx(cfg->baud,15,true)) goto fail;
    // Start draining RX before advertising the selected configuration.
    // DMA remains armed through HELLO, dispatch, replies and idle periods.
    rx_dma_start();
    mask=cfg->mask; active=true;
    uint8_t reply[EXT_FWD_REPLY_BYTES];
    ext_fwd_reply(reply,cfg->masks,ext_fwd_rate_phase(ext_fwd_best(cfg->masks),cfg->phase));
    /* HOST still has to finish its final probe gap and change SM0 to RX. */
    busy_wait_us_32(POLL_REPLY_GUARD_US);
    for(unsigned repeat=0;repeat<EXT_PROBE_REPEATS;++repeat)
        for(unsigned i=0;i<sizeof reply;++i) if(!send_return_probe(reply[i])) goto fail;
    uint8_t select[4];
    for(unsigned i=0;i<4;++i) if(!ext_sio_receive(NULL,&select[i])) goto fail;
    if(!ext_return_selection_valid(select)) goto fail;
    return_mask=cfg->return_mask=select[1];
    if(!arm_slave_tx(cfg->baud,return_mask,false)) goto fail;
    return true;
fail:
    ext_sio_idle(); return false;
}
#endif
bool ext_sio_send(void *unused,uint8_t value) {
    (void)unused;
    if(!active || !rx_dma_before_send()) return false;
#if defined(BOARD_M1)
    if(mask==15 || ext_fwd_extended(mask)) {
        uint16_t pair;
        if(!ext_frame16_queue(&tx_pending,value,&pair)) return true;
        return fifo_put(ext_fwd_extended(mask)?ext_fwd_pack_pair(mask,pair):(uint16_t)~pair);
    }
    return fifo_put(tx_words[value]);
#else
    if(return_mask==15) {
        uint16_t pair;
        if(!ext_frame16_queue(&tx_pending,value,&pair)) return true;
        return fifo_put(ext_return_pack4((uint8_t)~(pair>>8))) &&
               fifo_put(ext_return_pack4((uint8_t)~pair));
    }
    if(return_mask==1) return fifo_put((uint8_t)~value);
    uint64_t packed=ext_return_pack(return_mask,(uint8_t)~value);
    return fifo_put((uint32_t)(packed>>32)) && fifo_put((uint32_t)packed);
#endif
}
/* Aligned full-width pairs avoid per-byte staging and the second
 * RX DMA rearm check. Other cases use the original byte path. */
bool ext_sio_send16(void *unused,uint16_t value) {
#if defined(BOARD_M1)
    if((mask==15 || ext_fwd_extended(mask)) && !tx_pending) {
        return active && rx_dma_before_send() &&
            fifo_put(ext_fwd_extended(mask)?ext_fwd_pack_pair(mask,value):(uint16_t)~value);
    }
#else
    if(return_mask==15 && !tx_pending) {
        return active && rx_dma_before_send() &&
               fifo_put(ext_return_pack4((uint8_t)~(value>>8))) &&
               fifo_put(ext_return_pack4((uint8_t)~value));
    }
#endif
    return ext_sio_send(unused,(uint8_t)value) &&
           ext_sio_send(unused,(uint8_t)(value>>8));
}
/* The wire layer supplies an even block starting at a logical pair
 * boundary. Re-arm RX once, then stream CRC and FIFO writes in one loop. */
bool ext_sio_send_block_crc(void *unused,const uint8_t *p,size_t n,uint16_t *crc) {
    if(!active || (n&1u)) return false;
    if(!n) return true;
    uint16_t c=*crc;
#if defined(BOARD_M1)
    const bool wide=mask==15;
#else
    const bool wide=return_mask==15;
#endif
    if(wide && !tx_pending) {
        if(!rx_dma_before_send()) return false;
        for(;n;n-=2,p+=2) {
            uint16_t v=ext_get16(p);
            c=ext_wire_crc_step(ext_wire_crc_step(c,(uint8_t)v),(uint8_t)(v>>8));
#if defined(BOARD_M1)
            if(!fifo_put((uint16_t)~v)) return false;
#else
            if(!fifo_put(ext_return_pack4((uint8_t)~(v>>8))) ||
               !fifo_put(ext_return_pack4((uint8_t)~v))) return false;
#endif
        }
    } else {
        for(;n;n-=2,p+=2) {
            uint16_t v=ext_get16(p);
            c=ext_wire_crc_step(ext_wire_crc_step(c,(uint8_t)v),(uint8_t)(v>>8));
            if(!ext_sio_send16(unused,v)) return false;
        }
    }
    *crc=c;
    return true;
}
#if defined(BOARD_M1) && RPC_HOST_DMA_TX
bool ext_sio_send_request(void *unused, const uint8_t *request, size_t n, uint16_t crc) {
    (void)unused;
    rx_error = 0;
    if (!active || ext_fwd_extended(mask)) return false;
    if (tx_pending) return false;
    const size_t count = mask==15 ? ext_tx_request_words16(tx_frame, request, n, crc) :
        ext_tx_request_words(tx_frame, tx_words, request, n, crc);
    if (!count || !rx_dma_before_send()) return false;
    const unsigned ch = (unsigned)tx_dma_channel;
    dma_channel_hw_t *hw = dma_channel_hw_addr(ch);
    hw->al1_ctrl = DMA_CH0_CTRL_TRIG_READ_ERROR_BITS | DMA_CH0_CTRL_TRIG_WRITE_ERROR_BITS;
    dma_channel_config c = dma_channel_get_default_config(ch);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    channel_config_set_dreq(&c, pio_get_dreq(pio0, TX_SM, true));
    channel_config_set_irq_quiet(&c, true);
    __dmb();
    dma_channel_configure(ch, &c, &pio0->txf[TX_SM], tx_frame,
                          dma_encode_transfer_count(count), true);
    const uint32_t start = time_us_32();
    for (;;) {
        const uint32_t ctrl = hw->ctrl_trig;
        if (ctrl & DMA_CH0_CTRL_TRIG_AHB_ERROR_BITS) break;
        if (!(ctrl & DMA_CH0_CTRL_TRIG_BUSY_BITS)) {
            if (!hw->transfer_count) return true;
            break;
        }
        if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) break;
    }
    dma_channel_cleanup(ch);
    rx_error = 6;
    return false;
}
#endif
bool ext_sio_finish_tx(void *unused) {
    return active && (!tx_pending || ext_sio_send(unused,0));
}
bool ext_sio_finish_rx(void *unused) {
    (void)unused;
    if (!active) return false;
    if (!ext_frame16_finish(&rx_pending)) { rx_error=4; return false; }
    return true;
}
unsigned ext_sio_rx_error(void){return rx_error;}
static inline bool rx_status_ok(void) {
    if(pio_interrupt_get(pio0,RX_ERROR_IRQ)) {rx_error=2;return false;}
    if(pio0->fdebug&(1u<<(PIO_FDEBUG_RXSTALL_LSB+RX_SM))) {rx_error=3;return false;}
    return true;
}
static inline bool rx_wait_word(uint32_t *word) {
    uint32_t start=0;
    bool waiting=false;
    for(;;) {
        if(!rx_status_ok()) return false;
        int got=rx_dma_get(word);
        if(got<0) return false;
        if(got>0) return true;
        if(!waiting) {waiting=true;start=time_us_32();}
        else if((uint32_t)(time_us_32()-start)>=RX_TIMEOUT_US) {rx_error=1;return false;}
    }
}
#if defined(BOARD_M2)
static bool receive_forward_pair(uint16_t *value) {
    uint32_t a,b;
    if(!rx_wait_word(&a) || !rx_wait_word(&b)) return false;
    if(!ext_fwd_unpack_pair(mask,a,b,value)) {rx_error=4;return false;}
    return true;
}
#endif
bool ext_sio_receive(void *unused,uint8_t *value) {
    (void)unused; rx_error=0;
    if(!active) {rx_error=1;return false;}
    if(rx_pending) return rx_status_ok() && ext_frame16_take(&rx_pending,value);
#if defined(BOARD_M2)
    if(ext_fwd_extended(mask)) {
        uint16_t pair;
        if(!receive_forward_pair(&pair)) return false;
        *value=ext_frame16_split(&rx_pending,pair);
        return true;
    }
#endif
    uint32_t word;
    if(!rx_wait_word(&word)) return false;
#if defined(BOARD_M2)
    if(mask==15) {
        *value=ext_frame16_split(&rx_pending,ext_frame16_forward(word));
        return true;
    }
    if(mask&(mask-1u)) {
        unsigned v=ext_lane_unpack(mask,word);
#else
    if(return_mask==15) {
        *value=ext_frame16_split(&rx_pending,ext_frame16_return(word));
        return true;
    }
    if(return_mask&(return_mask-1u)) {
        unsigned v=ext_return_unpack(return_mask,word);
#endif
        if(v>255u) {rx_error=4;return false;}
        *value=(uint8_t)~v;return true;
    }
    if(word>>31) {rx_error=2;return false;}
    *value=(uint8_t)~(word>>23);return true;
}
bool ext_sio_receive16(void *unused,uint16_t *value) {
    rx_error=0;
    if(!active) {rx_error=1;return false;}
#if defined(BOARD_M2)
    if(ext_fwd_extended(mask) && !rx_pending) return receive_forward_pair(value);
    if(mask==15 && !rx_pending) {
        uint32_t word;
        if(!rx_wait_word(&word)) return false;
        *value=ext_frame16_forward(word);
        return true;
    }
#else
    if(return_mask==15 && !rx_pending) {
        uint32_t word;
        if(!rx_wait_word(&word)) return false;
        *value=ext_frame16_return(word);
        return true;
    }
#endif
    uint8_t lo,hi;
    if(!ext_sio_receive(unused,&lo) || !ext_sio_receive(unused,&hi)) return false;
    *value=(uint16_t)lo | ((uint16_t)hi<<8);
    return true;
}
/* Decode directly into the existing wire buffer. Keep all per-word DMA,
 * PIO STOP, RXSTALL and timeout checks; only remove callback/staging cost. */
bool ext_sio_receive_block(void *unused,uint8_t *p,size_t n) {
    rx_error=0;
    if(!active) {rx_error=1;return false;}
    if(n&1u) {rx_error=4;return false;}
#if defined(BOARD_M2)
    const bool wide=mask==15;
#else
    const bool wide=return_mask==15;
#endif
    if(wide && !rx_pending) {
        for(;n;n-=2,p+=2) {
            uint32_t word;
            if(!rx_wait_word(&word)) return false;
#if defined(BOARD_M2)
            ext_put16(p,ext_frame16_forward(word));
#else
            ext_put16(p,ext_frame16_return(word));
#endif
        }
    } else {
        for(;n;n-=2,p+=2) {
            uint16_t v;
            if(!ext_sio_receive16(unused,&v)) return false;
            ext_put16(p,v);
        }
    }
    return true;
}
void ext_sio_led(unsigned code) {
    uint32_t phase=(time_us_32()/1000u)%2000u;
    gpio_put(PICO_DEFAULT_LED_PIN,code==0 || (phase<code*300u && phase%300u<120u));
}
