/* Included after ext_sio_idle(). PIO0 remains the sole transport PIO. */
#if defined(BOARD_M1)
static bool load_host_program(const pio_program_t *program) {
    clear_sm(pio0,TX_SM);
    if(host_program==program) return true;
    if(host_program) pio_remove_program(pio0,host_program,tx_offset);
    host_program=NULL;
    int off=pio_add_program(pio0,program);
    if(off<0) return false;
    tx_offset=(uint8_t)off;
    host_program=program;
    return true;
}
static bool arm_host_probe(uint32_t baud,unsigned lanes) {
    /* Same program and preloaded FIFO as the established SLAVE probe TX.
     * The forward output window is different; directions never reverse. */
    if(!load_host_program(&ext_return_probe_tx_program)) return false;
    pio_sm_config c=ext_return_probe_tx_program_get_default_config(tx_offset);
    if(!divider(&c,baud)) return false;
    sm_config_set_out_pins(&c,14,16);
    sm_config_set_out_shift(&c,true,false,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_TX);
    if(pio_sm_init(pio0,TX_SM,tx_offset,&c)) return false;
    uint32_t owned=(uint32_t)fwd_pool<<14;
    pio_sm_set_pins_with_mask(pio0,TX_SM,0,owned);
    pio_sm_set_pindirs_with_mask(pio0,TX_SM,(uint32_t)lanes<<14,owned);
    return true;
}
#else
/* SLAVE discovery: group RX at 0..8, probe RX at 9..14, UART RX at
 * 15..20. After selecting an extended mask, replace group+probe with
 * the 12-word receiver. The return transmitter still fits at 21..31. */
static bool wide_rx_loaded;
static void restore_forward_rx(void) {
    if(!wide_rx_loaded) return;
    /* ext_sio_idle() has disabled both operational SMs and stopped DMA. */
    if(return_program) {
        pio_remove_program(pio0,return_program,tx_offset);
        return_program=NULL;
    }
    pio_remove_program(pio0,&ext_forward_wide_rx_program,0);
    if(pio_add_program_at_offset(pio0,&ext_group_rx_program,0)<0 ||
       pio_add_program_at_offset(pio0,&ext_forward_probe_rx_program,9)<0)
        panic("EXT: cannot restore discovery programs");
    wide_rx_loaded=false;
}
static bool arm_forward_wide_rx(uint32_t baud,ext_fwd_mask_t lanes,unsigned ref,unsigned phase) {
    unsigned symbols=ext_fwd_symbols(lanes);
    if(phase>=EXT_FWD_PHASE_COUNT || (symbols!=3 && symbols!=4) || ext_fwd_width(lanes)<4 ||
        !ext_fwd_window_fits(EXT_FWD_M2_TEST_SLAVE,package_b,lanes,20,16)) return false;
    /* All three discovery SMs are disabled before this function. */
    if(return_program) {
        pio_remove_program(pio0,return_program,tx_offset);
        return_program=NULL;
    }
    pio_remove_program(pio0,&ext_group_rx_program,0);
    pio_remove_program(pio0,&ext_forward_probe_rx_program,9);
    if(pio_add_program_at_offset(pio0,&ext_forward_wide_rx_program,0)<0) {
        if(pio_add_program_at_offset(pio0,&ext_group_rx_program,0)<0 ||
           pio_add_program_at_offset(pio0,&ext_forward_probe_rx_program,9)<0)
            panic("EXT: cannot restore discovery programs");
        return false;
    }
    wide_rx_loaded=true;
    pio_sm_config c=ext_forward_wide_rx_program_get_default_config(0);
    if(!divider(&c,baud)) return false;
    sm_config_set_in_pins(&c,20);
    sm_config_set_jmp_pin(&c,ref);
    sm_config_set_in_shift(&c,true,false,32);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_RX);
    if(pio_sm_init(pio0,RX_SM,0,&c)) return false;
    const unsigned relative=(ref+32u-20u)&31u;
    pio0->instr_mem[0]=pio_encode_wait_pin(true,relative);
    pio0->instr_mem[1]=pio_encode_nop()|pio_encode_delay(ext_fwd_phase_delay(phase));
    pio0->instr_mem[11]=pio_encode_wait_pin(false,relative);
    /* Same 8 cycles/sample as the legacy receiver. For 6 lanes, stop
     * immediately after the third sample instead of taking a fourth. */
    if(symbols==3) {
        pio0->instr_mem[6]=pio_encode_jmp_pin(10);
        pio0->instr_mem[7]=pio_encode_nop();
    }
    pio_interrupt_clear(pio0,RX_ERROR_IRQ);
    pio_sm_set_enabled(pio0,RX_SM,true);
    return true;
}
#endif
