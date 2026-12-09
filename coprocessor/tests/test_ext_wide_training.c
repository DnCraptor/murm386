/* Host-native control/cleanup test of the real ext_wide_train.inl.
 * Build separately with -DBOARD_M1=1 and -DBOARD_M2=1, both with
 * -DEXT_WIDE_TRAIN_TEST=1. Mocked PIO/DMA: not a timing or SDK test. */
#include "../ext_sio.h"
#include "../ext_wide_discovery.h"
#include "../ext_wide_select.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

typedef const volatile uint32_t io_ro_32;
static uint32_t package_sel;
static uint8_t wide_stage;
#define SYSINFO_BASE ((uintptr_t)&package_sel)
#define SYSINFO_PACKAGE_SEL_OFFSET 0
#define PIO_FDEBUG_TXSTALL_LSB 24
#define EXT_RX_FRAME_WORDS 136
#define RX_TIMEOUT_US 100000u
#define RX_ERROR_IRQ 0
#define TX_SM 0
#define RX_SM 1
#define PIO_FIFO_JOIN_TX 1
#define PIO_FIFO_JOIN_RX 2
typedef struct { uint32_t fdebug; } mock_pio;
static mock_pio pio;
#define pio0 (&pio)
typedef struct { unsigned base,count,join; bool push; } pio_sm_config;
typedef struct { unsigned len; } pio_program_t;
static unsigned restores, programs, removed, nwords, nreceived, nsend, nr, nw;
static uint32_t directions, muxed, values, ticks, words[18];
static bool enabled, trainer, dma, fail_alloc, fail_init, fail_data, fail_done, fail_stop, fail_stall, stale_reply;
static uint8_t txmsg[EXT_WIDE_CONTROL_BYTES], rxmsg[2*EXT_WIDE_CONTROL_BYTES];
static ext_wide_control offer, reply;
static unsigned active_sm;
static uint32_t time_us_32(void) { ticks += 500u; return ticks; }
static unsigned pio_get_gpio_base(mock_pio *p) { assert(p==pio0); return 0; }
static void panic(const char *s) { (void)s; abort(); }
static bool divider(pio_sm_config *c,uint32_t baud) { (void)c; return baud==1000000u; }
static void clear_sm(mock_pio *p,unsigned sm) { assert(p==pio0); (void)sm; enabled=false; }
static void mux_input(unsigned pin) { assert(!(directions&(1u<<pin))); muxed|=1u<<pin; }
#if defined(BOARD_M1)
static void pio_sm_set_pins_with_mask(mock_pio *p,unsigned sm,uint32_t v,uint32_t m) {
    assert(p==pio0 && !enabled); (void)sm; values=(values&~m)|(v&m);
}
#endif
static void pio_sm_set_pindirs_with_mask(mock_pio *p,unsigned sm,uint32_t d,uint32_t m) {
    assert(p==pio0 && !enabled); (void)sm; directions=(directions&~m)|(d&m);
}
static void pio_remove_program(mock_pio *p,const pio_program_t *prog,unsigned off) {
    assert(p==pio0 && !enabled && off==7); assert(prog->len); ++removed; trainer=false;
}
static int pio_add_program(mock_pio *p,const pio_program_t *prog) {
    assert(p==pio0 && !enabled); ++programs;
    trainer=prog->len<7;
    return trainer&&fail_alloc ? -1 : 7;
}
static void pio_sm_set_enabled(mock_pio *p,unsigned sm,bool on) {
    assert(p==pio0); enabled=on; active_sm=sm;
    if (on) { assert(trainer); p->fdebug=0; }
}
static int pio_sm_init(mock_pio *p,unsigned sm,unsigned off,const pio_sm_config *c) {
    assert(p==pio0 && !enabled && trainer && off==7 && c->base==0 && c->count==32 && !c->push);
    active_sm=sm; return fail_init;
}
static void pio_interrupt_clear(mock_pio *p,unsigned irq) { assert(p==pio0 && irq<=1); }
static bool pio_interrupt_get(mock_pio *p,unsigned irq) {
    assert(p==pio0 && irq==1 && enabled);
    if(fail_stall) p->fdebug|=1u<<PIO_FDEBUG_TXSTALL_LSB;
    return !fail_done && (active_sm==TX_SM?nwords==18:nreceived==17);
}
static void sm_config_set_fifo_join(pio_sm_config *c,unsigned join) { c->join=join; }
static bool drain(void) { return true; }
bool ext_sio_send(void *ctx,uint8_t v) { assert(!ctx && nsend<sizeof txmsg); txmsg[nsend++]=v; return true; }
bool ext_sio_receive(void *ctx,uint8_t *v) { assert(!ctx && nr<nw); *v=rxmsg[nr++]; return true; }
bool ext_sio_finish_rx(void *ctx) { assert(!ctx && nr%EXT_WIDE_CONTROL_BYTES==0); return true; }
#if defined(BOARD_M1)
static uint8_t tx_offset=7;
static const uint8_t pins[]={14,15,16,17};
static const pio_program_t ext_group_tx_program={7},ext_wide_train_tx_program={5};
static pio_sm_config ext_wide_train_tx_program_get_default_config(unsigned off) { assert(off==7); return (pio_sm_config){0}; }
static void sm_config_set_out_pins(pio_sm_config *c,unsigned b,unsigned n) { c->base=b;c->count=n; }
static void sm_config_set_out_shift(pio_sm_config *c,bool right,bool pull,unsigned n) { assert(right&&n==32); c->push=pull; }
static bool rx_dma_before_send(void) { return true; }
static unsigned ext_frame_symbols(unsigned lanes) { assert(lanes==15); return 4; }
static bool arm_host_tx(uint32_t baud,unsigned mask,unsigned symbols) {
    assert(!enabled && !trainer && baud==48000000u && mask==15 && symbols==4);
    assert(!(directions&((1u<<18)|(1u<<19)))); ++restores;
    directions|=15u<<14; return true;
}
static void busy_wait_us_32(unsigned us) { assert(us==1000); }
static void pio_sm_put(mock_pio *p,unsigned sm,uint32_t word) {
    assert(p==pio0 && sm==TX_SM && nwords<18 && (nwords<8?!enabled:enabled));
    assert(!(word&~directions)); words[nwords++]=word;
}
static bool fifo_put(uint32_t word) { if(fail_data) return false; pio_sm_put(pio0,TX_SM,word); return true; }
bool ext_sio_finish_tx(void *ctx) {
    assert(!ctx && nsend==sizeof txmsg && !nw);
    assert(ext_wide_decode(&offer,txmsg,sizeof txmsg) && offer.kind==EXT_WIDE_OFFER);
    assert(ext_wide_encode(rxmsg,&offer)); reply=offer; reply.kind=EXT_WIDE_RESULT;
    reply.accepted=offer.offered; if(stale_reply) ++reply.token;
    assert(ext_wide_encode(rxmsg+sizeof txmsg,&reply)); nw=sizeof rxmsg; return true;
}
#else
static uint8_t group_offset=7;
static const uint8_t pins[]={20,21,26,27};
static const pio_program_t ext_group_rx_program={9},ext_wide_train_rx_program={6};
static pio_sm_config ext_wide_train_rx_program_get_default_config(unsigned off) { assert(off==7); return (pio_sm_config){0}; }
static void sm_config_set_in_pins(pio_sm_config *c,unsigned b) { c->base=b; }
static void sm_config_set_in_pin_count(pio_sm_config *c,unsigned n) { c->count=n; }
static void sm_config_set_in_shift(pio_sm_config *c,bool right,bool push,unsigned n) { assert(right&&n==32); c->push=push; }
static void rx_dma_start(void) { assert(!dma); dma=true; }
static void rx_dma_stop(void) { dma=false; }
static bool rx_status_ok(void) { return true; }
static bool rx_wait_word(uint32_t *word) {
    assert(dma&&enabled&&active_sm==RX_SM&&nreceived<17);
    if(fail_data) return false;
    *word=nreceived==16?(fail_stop?(1u<<27):0):words[nreceived]; ++nreceived; return true;
}
static bool arm_data_rx(uint32_t baud,unsigned mask,unsigned base,unsigned ref) {
    assert(!enabled && !trainer && !dma && baud==48000000u && mask==15 && base==20 && ref==27);
    ++restores; return true;
}
bool ext_sio_finish_tx(void *ctx) {
    assert(!ctx && nsend==sizeof txmsg);
    assert(ext_wide_decode(&reply,txmsg,sizeof txmsg));
    if(reply.kind==EXT_WIDE_OFFER) { assert(!restores && reply.offered==offer.offered); }
    else { assert(restores==1 && ext_wide_matches(&offer,&reply)); }
    nsend=0; return true;
}
#endif
#include "../ext_wide_train.inl"

static void reset(bool b) {
    wide_stage=0;
    package_sel=!b; ticks=nwords=nreceived=nsend=nr=nw=restores=programs=removed=0;
    directions=values=muxed=0; enabled=trainer=false; dma=true;
    fail_alloc=fail_init=fail_data=fail_done=fail_stop=fail_stall=stale_reply=false;
#if defined(BOARD_M2)
    offer=(ext_wide_control){.kind=EXT_WIDE_OFFER,.token=0x4b19,.offered=0x3f};
    assert(ext_wide_encode(rxmsg,&offer)); nw=EXT_WIDE_CONTROL_BYTES;
    for(unsigned i=0;i<16;++i)
        assert(ext_wide_tx_symbol(EXT_FWD_M2_HOST,b,0x3f,offer.offered,offer.token,i,&words[i]));
#endif
}
int main(void) {
    /* Extended SELECT must be opt-in and the ordinary fallback identical
     * to r23. Test every return mask and all single-bit corruptions. */
    for (unsigned m=0;m<16;++m) for(unsigned t=0;t<2;++t) {
        uint8_t sel[4]; bool train=false;
        ext_wide_select(sel,m,t);
        assert(ext_wide_select_decode(sel,&train)==(bool)(m&1u));
        if (!(m&1u)) continue;
        assert(train==(bool)t);
        for (unsigned bit=0;bit<32;++bit) {
            sel[bit/8]^=(uint8_t)(1u<<(bit%8));
            assert(!ext_wide_select_decode(sel,&train));
            sel[bit/8]^=(uint8_t)(1u<<(bit%8));
        }
    }
    for(unsigned b=0;b<2;++b) for(unsigned trial=0;trial<6;++trial) {
        reset(b);
        fail_alloc=trial==1; fail_init=trial==2; fail_data=trial==3; fail_done=trial==4;
        ext_link_config cfg={.baud=48000000u,.mask=15,.return_mask=15};
#if defined(BOARD_M1)
        fail_stall=trial==5;
        bool ok=wide_train_host(&cfg);
        assert(!(directions&((1u<<18)|(1u<<19))));
        assert(!(muxed&(1u<<19))||b);
        if(ok) {
            assert(cfg.wide_offered==(b?0x3f:0x1f) && cfg.wide_accepted==cfg.wide_offered);
            assert(nwords==18 && !words[17]);
            assert(words[0]==ext_wide_gpio_mask(EXT_FWD_M1_HOST,b,offer.offered));
            for(unsigned i=0;i<16;++i) {
                uint32_t expected;
                assert(ext_wide_tx_symbol(EXT_FWD_M1_HOST,b,0x3f,offer.offered,offer.token,i,&expected));
                assert(words[i+1]==expected);
            }
        }
#else
        fail_stop=trial==5;
        bool ok=wide_train_slave(&cfg);
        assert(!directions && (!(muxed&(1u<<8))||b));
        assert((muxed&(1u<<8))||!b);
        if(ok) assert(cfg.wide_offered==0x3f && cfg.wide_accepted==0x3f && !cfg.wide_conflict);
#endif
        assert(ok==(trial==0));
#if defined(BOARD_M1)
        const uint8_t expected[]={WIDE_STAGE_OK,WIDE_STAGE_CONFIG,WIDE_STAGE_CONFIG,
                                  WIDE_STAGE_DATA,WIDE_STAGE_DONE,WIDE_STAGE_FRAMING};
#else
        const uint8_t expected[]={WIDE_STAGE_OK,WIDE_STAGE_CONFIG,WIDE_STAGE_CONFIG,
                                  WIDE_STAGE_DATA,WIDE_STAGE_DONE,WIDE_STAGE_FRAMING};
#endif
        assert(wide_stage==expected[trial]);
        assert(restores==1 && programs==2 && removed==(fail_alloc?1u:2u));
        assert(!trainer&&!enabled);
    }
#if defined(BOARD_M1)
    reset(true); stale_reply=true;
    ext_link_config cfg={.baud=48000000u,.mask=15,.return_mask=15};
    assert(!wide_train_host(&cfg) && restores==1 && !(directions&((1u<<18)|(1u<<19))));
#endif
    puts("EXT wide training: real bench helpers, success/fault cleanup PASS");
    return 0;
}
