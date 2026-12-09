/* Included at the end of ext_sio.c; opt-in bench only. The original link
 * stays at r23 (legacy masks, data framing and return width). Both bench
 * peers must opt in: OFFER/echo/training/RESULT follow the legacy SELECT
 * and precede the existing HELLO. No GPIO probing in production builds. */
#include "ext_wide_discovery.h"

#ifndef EXT_WIDE_WIRED_MASK
#define EXT_WIDE_WIRED_MASK 0x003fu
#endif
_Static_assert((EXT_WIDE_WIRED_MASK & ~EXT_WIDE_M1_M2_BENCH) == 0 &&
               (EXT_WIDE_WIRED_MASK & EXT_FWD_BIT(EXT_FWD_8)),
               "M1-M2 bench wiring: only EXT2/4/6/8/10/12, EXT8 required");
enum { WIDE_BAUD = 1000000u, WIDE_GUARD_US = 1000u,
       WIDE_DONE_IRQ = 1, WIDE_RX_WORDS = EXT_WIDE_SAMPLES + 1 };
_Static_assert(EXT_RX_FRAME_WORDS >= WIDE_RX_WORDS, "training DMA frame");

static bool wide_package_b(void) {
    /* Same runtime package test as board_config.h; no dependency on a
     * build-time Pico board name or on the PSRAM override variable. */
    return !(*(io_ro_32 *)(SYSINFO_BASE + SYSINFO_PACKAGE_SEL_OFFSET) & 1u);
}
static bool wide_send_control(const ext_wide_control *c) {
    uint8_t data[EXT_WIDE_CONTROL_BYTES];
    if (!ext_wide_encode(data, c)) return false;
    for (unsigned i = 0; i < sizeof data; ++i)
        if (!ext_sio_send(NULL, data[i])) return false;
    return ext_sio_finish_tx(NULL) && drain();
}
static bool wide_recv_control(ext_wide_control *c) {
    uint8_t data[EXT_WIDE_CONTROL_BYTES];
    for (unsigned i = 0; i < sizeof data; ++i)
        if (!ext_sio_receive(NULL, &data[i])) return false;
    return ext_sio_finish_rx(NULL) && ext_wide_decode(c, data, sizeof data);
}
static bool wide_wait_done(void) {
    const uint32_t start = time_us_32();
    while (!pio_interrupt_get(pio0, WIDE_DONE_IRQ))
        if ((uint32_t)(time_us_32() - start) >= RX_TIMEOUT_US) return false;
    return true;
}

#if defined(BOARD_M1)
static bool wide_train_tx(const ext_link_config *cfg, const ext_wide_control *offer,
                          bool b) {
    uint32_t words[EXT_WIDE_SAMPLES + 2];
    const uint32_t outputs = ext_wide_gpio_mask(EXT_FWD_M1_HOST, b, offer->offered);
    const uint32_t owned = outputs | (15u << pins[0]);
    words[0] = outputs; /* START: all offered lines high */
    for (unsigned i = 0; i < EXT_WIDE_SAMPLES; ++i)
        if (!ext_wide_tx_symbol(EXT_FWD_M1_HOST, b, EXT_WIDE_WIRED_MASK,
                                offer->offered, offer->token, i, &words[i + 1]))
            return false;
    words[EXT_WIDE_SAMPLES + 1] = 0; /* STOP, then remain low */
    /* The READY echo has been consumed; arm the legacy return DMA before
     * this nonstandard TX frame. No legacy RX data are discarded. */
    if (!rx_dma_before_send() || !drain()) return false;
    wide_stage = WIDE_STAGE_CONFIG;
    clear_sm(pio0, TX_SM);
    pio_sm_set_pins_with_mask(pio0, TX_SM, 0, owned);
    pio_sm_set_pindirs_with_mask(pio0, TX_SM, 0, owned);
    for (unsigned i = 0; i < EXT_FWD_COUNT; ++i)
        if (offer->offered & EXT_FWD_BIT(i))
            mux_input((unsigned)ext_fwd_gpio(EXT_FWD_M1_HOST, b, i));

    /* PIO0 has room only by replacing the inactive legacy TX program.
     * The RX programs and negotiated return channel remain untouched. */
    pio_remove_program(pio0, &ext_group_tx_program, tx_offset);
    int off = pio_add_program(pio0, &ext_wide_train_tx_program);
    bool ok = false;
    if (off >= 0) {
        pio_sm_config c = ext_wide_train_tx_program_get_default_config((unsigned)off);
        sm_config_set_out_pins(&c, 0, 32);
        sm_config_set_out_shift(&c, true, false, 32);
        sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
        if (divider(&c, WIDE_BAUD) && !pio_sm_init(pio0, TX_SM, (unsigned)off, &c)) {
            pio_sm_set_pins_with_mask(pio0, TX_SM, 0, owned);
            pio_sm_set_pindirs_with_mask(pio0, TX_SM, outputs, owned);
            pio_interrupt_clear(pio0, WIDE_DONE_IRQ);
            pio0->fdebug = 1u << (PIO_FDEBUG_TXSTALL_LSB + TX_SM);
            /* Preload the entire joined FIFO before enabling. IRQ WAIT
             * after STOP means TXSTALL is an actual in-frame underrun. */
            for (unsigned i = 0; i < 8; ++i) pio_sm_put(pio0, TX_SM, words[i]);
            busy_wait_us_32(WIDE_GUARD_US);
            pio_sm_set_enabled(pio0, TX_SM, true);
            ok = true;
            wide_stage = WIDE_STAGE_DATA;
            for (unsigned i = 8; i < sizeof words / sizeof words[0]; ++i)
                if (!fifo_put(words[i])) { ok = false; break; }
            if (ok) {
                wide_stage = WIDE_STAGE_DONE;
                ok = wide_wait_done();
            }
            if (ok) {
                wide_stage = WIDE_STAGE_FRAMING;
                ok = !(pio0->fdebug & (1u << (PIO_FDEBUG_TXSTALL_LSB + TX_SM)));
            }
        }
        clear_sm(pio0, TX_SM);
        pio_interrupt_clear(pio0, WIDE_DONE_IRQ);
        pio_sm_set_pins_with_mask(pio0, TX_SM, 0, owned);
        pio_sm_set_pindirs_with_mask(pio0, TX_SM, 0, owned);
        pio_remove_program(pio0, &ext_wide_train_tx_program, (unsigned)off);
    }
    int restored = pio_add_program(pio0, &ext_group_tx_program);
    if (restored < 0) panic("EXT: cannot restore TX program");
    tx_offset = (uint8_t)restored;
    /* Restore even on a failed trial; ext_sio_idle only knows legacy pins. */
    if (!arm_host_tx(cfg->baud, cfg->mask, ext_frame_symbols(cfg->mask))) {
        wide_stage = WIDE_STAGE_RESTORE;
        return false;
    }
    return ok;
}
static bool wide_train_host(ext_link_config *cfg) {
    wide_stage = WIDE_STAGE_CONFIG;
    if (pio_get_gpio_base(pio0) != 0) return false;
    const bool b = wide_package_b();
    ext_wide_control offer = { .kind = EXT_WIDE_OFFER, .token = (uint16_t)time_us_32(),
        .offered = ext_wide_offer_mask(EXT_FWD_M1_HOST, b, EXT_WIDE_WIRED_MASK) };
    ext_wide_control echo, result;
    cfg->wide_offered = offer.offered;
    wide_stage = WIDE_STAGE_OFFER;
    if (!wide_send_control(&offer)) return false;
    wide_stage = WIDE_STAGE_ECHO;
    if (!wide_recv_control(&echo)) return false;
    wide_stage = WIDE_STAGE_VALIDATE;
    if (echo.kind != EXT_WIDE_OFFER || echo.token != offer.token ||
        echo.offered != offer.offered) return false;
    wide_stage = WIDE_STAGE_CONFIG;
    if (!wide_train_tx(cfg, &offer, b)) return false;
    wide_stage = WIDE_STAGE_RESULT;
    if (!wide_recv_control(&result)) return false;
    wide_stage = WIDE_STAGE_RESULT_CHECK;
    if (!ext_wide_matches(&offer, &result)) return false;
    cfg->wide_accepted = result.accepted;
    cfg->wide_conflict = result.conflict;
    wide_stage = WIDE_STAGE_OK;
    return true;
}
#else
static bool wide_train_rx(const ext_link_config *cfg, const ext_wide_control *offer,
                          ext_wide_rx *rx, bool b) {
    const uint32_t inputs = ext_wide_gpio_mask(EXT_FWD_M2_TEST_SLAVE, b, rx->mapped);
    const uint32_t stop_mask = ext_wide_gpio_mask(EXT_FWD_M2_TEST_SLAVE, b, offer->offered);
    wide_stage = WIDE_STAGE_CONFIG;
    pio_sm_set_enabled(pio0, RX_SM, false);
    rx_dma_stop();
    clear_sm(pio0, RX_SM);
    pio_sm_set_pindirs_with_mask(pio0, RX_SM, 0, inputs);
    /* Listen on the entire mapped pool, including unoffered inputs so
     * an aliased/miswired signature can disqualify its source. */
    for (unsigned i = 0; i < EXT_FWD_COUNT; ++i)
        if (rx->mapped & EXT_FWD_BIT(i))
            mux_input((unsigned)ext_fwd_gpio(EXT_FWD_M2_TEST_SLAVE, b, i));
    pio_remove_program(pio0, &ext_group_rx_program, group_offset);
    int off = pio_add_program(pio0, &ext_wide_train_rx_program);
    bool ok = false;
    if (off >= 0) {
        pio_sm_config c = ext_wide_train_rx_program_get_default_config((unsigned)off);
        sm_config_set_in_pins(&c, 0); /* full GP0..31, no wrap assumption */
        sm_config_set_in_pin_count(&c, 32);
        sm_config_set_in_shift(&c, true, false, 32);
        sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
        if (divider(&c, WIDE_BAUD) && !pio_sm_init(pio0, RX_SM, (unsigned)off, &c)) {
            pio_interrupt_clear(pio0, RX_ERROR_IRQ);
            pio_interrupt_clear(pio0, WIDE_DONE_IRQ);
            rx_dma_start();
            pio_sm_set_enabled(pio0, RX_SM, true);
            uint32_t word;
            ok = true;
            wide_stage = WIDE_STAGE_DATA;
            for (unsigned i = 0; i < EXT_WIDE_SAMPLES; ++i)
                if (!rx_wait_word(&word) || !ext_wide_rx_sample(rx, word)) {
                    ok = false; break;
                }
            if (ok) {
                wide_stage = WIDE_STAGE_FRAMING;
                ok = rx_wait_word(&word) && !(word & stop_mask);
            }
            if (ok) {
                wide_stage = WIDE_STAGE_DONE;
                ok = wide_wait_done() && rx_status_ok();
            }
            pio_sm_set_enabled(pio0, RX_SM, false);
            rx_dma_stop();
        }
        clear_sm(pio0, RX_SM);
        pio_interrupt_clear(pio0, WIDE_DONE_IRQ);
        pio_remove_program(pio0, &ext_wide_train_rx_program, (unsigned)off);
    }
    int restored = pio_add_program(pio0, &ext_group_rx_program);
    if (restored < 0) panic("EXT: cannot restore RX program");
    group_offset = (uint8_t)restored;
    unsigned ref = pins[31u - __builtin_clz(cfg->mask)];
    if (!arm_data_rx(cfg->baud, cfg->mask, 20, ref)) {
        wide_stage = WIDE_STAGE_RESTORE;
        return false;
    }
    rx_dma_start();
    return ok;
}
static bool wide_train_slave(ext_link_config *cfg) {
    wide_stage = WIDE_STAGE_CONFIG;
    if (pio_get_gpio_base(pio0) != 0) return false;
    const bool b = wide_package_b();
    ext_wide_control offer, result;
    ext_wide_rx rx;
    wide_stage = WIDE_STAGE_OFFER;
    if (!wide_recv_control(&offer)) return false;
    wide_stage = WIDE_STAGE_VALIDATE;
    if (offer.kind != EXT_WIDE_OFFER || (offer.offered & ~EXT_WIDE_M1_M2_BENCH) ||
        !ext_wide_rx_init(&rx, EXT_FWD_M2_TEST_SLAVE, b, 0, 32)) return false;
    wide_stage = WIDE_STAGE_ECHO;
    if (!wide_send_control(&offer)) return false;
    if (!wide_train_rx(cfg, &offer, &rx, b)) return false;
    wide_stage = WIDE_STAGE_RESULT_CHECK;
    if (!ext_wide_rx_result(&rx, &offer, &result)) return false;
    cfg->wide_offered = offer.offered;
    cfg->wide_accepted = result.accepted;
    cfg->wide_conflict = result.conflict;
    wide_stage = WIDE_STAGE_RESULT;
    if (!wide_send_control(&result)) return false;
    wide_stage = WIDE_STAGE_OK;
    return true;
}
#endif
