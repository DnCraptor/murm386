#include "ext_frame16.h"
#include "ext_tx_frame.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* PIO RX shifts each eight-pin sample into the top of ISR. Four
 * samples fill one word. Unused pin bits are deliberately noisy. */
static uint32_t forward_samples(uint16_t pair) {
    uint32_t w=0;
    for(unsigned i=0;i<4;++i) {
        unsigned n=((uint16_t)~pair>>(4*i))&15u;
        w|=(uint32_t)((n&3u)|((n&12u)<<4)|0x3cu)<<(8*i);
    }
    return w;
}
static unsigned return_sample(unsigned tx) {
    return ((tx>>13)&1u)|((tx&6u)<<3)|((tx&1u)<<6)|0x8eu;
}
static uint32_t return_samples(uint16_t pair) {
    /* First FIFO word is symbols 2/3; second is symbols 0/1. */
    uint32_t hi=ext_return_pack4((uint8_t)~(pair>>8));
    uint32_t lo=ext_return_pack4((uint8_t)~pair);
    return return_sample(lo) | (return_sample(lo>>16)<<8) |
           (return_sample(hi)<<16) | (return_sample(hi>>16)<<24);
}
static void test_pairs(void) {
    for(unsigned m=1;m<=15;++m)
        assert(ext_frame_symbols(m)==(m==15?4:ext_symbols(m)));
    for(unsigned v=0;v<65536;++v) {
        uint16_t pending=0,pair=0;
        uint8_t b=0;
        assert(!ext_frame16_queue(&pending,(uint8_t)v,&pair));
        assert(ext_frame16_queue(&pending,(uint8_t)(v>>8),&pair));
        assert(pair==v && !pending);
        assert(ext_frame16_forward(forward_samples(pair))==v);
        assert(ext_frame16_return(return_samples(pair))==v);
        /* Check every unused GPIO bit independently, with all active
         * data combinations. Other pads may change during a frame. */
        for(unsigned bit=0;bit<32;++bit) {
            uint32_t flip=1u<<bit;
            if(flip & 0x3c3c3c3cu)
                assert(ext_frame16_forward(forward_samples(pair)^flip)==v);
            if(flip & 0x8e8e8e8eu)
                assert(ext_frame16_return(return_samples(pair)^flip)==v);
        }
        assert(ext_frame16_forward(forward_samples(pair)^0x3c3c3c3cu)==v);
        assert(ext_frame16_return(return_samples(pair)^0x8e8e8e8eu)==v);
        assert(ext_frame16_split(&pending,pair)==(uint8_t)v);
        assert(ext_frame16_take(&pending,&b) && b==(uint8_t)(v>>8));
        assert(!pending && !ext_frame16_take(&pending,&b));
        (void)ext_frame16_split(&pending,pair);
        assert(ext_frame16_finish(&pending)==((v>>8)==0));
    }
}

/* The mock link stores complete logical physical frames, not bytes
 * that could be visible before their partner arrived. */
typedef struct {
    uint16_t rx[EXT_RPC_FRAME+16],tx[EXT_RPC_FRAME+16];
    size_t len,pos,sent;
    uint16_t tx_pending,rx_pending;
    bool wide_tx,wide_rx;
    unsigned sent_pairs, received_pairs, sent_blocks, received_blocks;
} bus;
static bool send(void *ctx,uint8_t v) {
    bus *b=ctx;
    uint16_t p=v;
    if(b->wide_tx && !ext_frame16_queue(&b->tx_pending,v,&p)) return true;
    if(b->sent==sizeof b->tx/sizeof b->tx[0]) return false;
    b->tx[b->sent++]=p;
    return true;
}
static bool receive(void *ctx,uint8_t *v) {
    bus *b=ctx;
    if(ext_frame16_take(&b->rx_pending,v)) return true;
    if(b->pos==b->len) return false;
    uint16_t p=b->rx[b->pos++];
    *v=b->wide_rx?ext_frame16_split(&b->rx_pending,p):(uint8_t)p;
    return true;
}
static bool finish_tx(void *ctx) {
    bus *b=ctx;
    return !b->tx_pending || send(ctx,0);
}
static bool finish_rx(void *ctx) {
    bus *b=ctx;
    return ext_frame16_finish(&b->rx_pending);
}
static bool send16(void *ctx,uint16_t v) {
    bus *b=ctx;
    if(b->wide_tx && !b->tx_pending) {
        if(b->sent==sizeof b->tx/sizeof b->tx[0]) return false;
        b->tx[b->sent++]=v;
        ++b->sent_pairs;
        return true;
    }
    return send(ctx,(uint8_t)v) && send(ctx,(uint8_t)(v>>8));
}
static bool receive16(void *ctx,uint16_t *v) {
    bus *b=ctx;
    if(b->wide_rx && !b->rx_pending) {
        if(b->pos==b->len) return false;
        *v=b->rx[b->pos++];
        ++b->received_pairs;
        return true;
    }
    uint8_t lo,hi;
    if(!receive(ctx,&lo) || !receive(ctx,&hi)) return false;
    *v=(uint16_t)lo | ((uint16_t)hi<<8);
    return true;
}
static bool send_block_crc(void *ctx,const uint8_t *p,size_t n,uint16_t *crc) {
    bus *b=ctx;
    assert(n>=4 && !(n&1u));
    ++b->sent_blocks;
    for(;n;n-=2,p+=2) {
        uint16_t v=ext_get16(p);
        *crc=ext_wire_crc_step(ext_wire_crc_step(*crc,p[0]),p[1]);
        if(!send16(ctx,v)) return false;
    }
    return true;
}
static bool receive_block(void *ctx,uint8_t *p,size_t n) {
    bus *b=ctx;
    assert(n>=4 && !(n&1u));
    ++b->received_blocks;
    for(;n;n-=2,p+=2) {
        uint16_t v;
        if(!receive16(ctx,&v)) return false;
        ext_put16(p,v);
    }
    return true;
}
static const ext_wire_io byte_io={send,receive,finish_tx,finish_rx,NULL,NULL,NULL,NULL};
static const ext_wire_io pair_io={send,receive,finish_tx,finish_rx,send16,receive16,NULL,NULL};
static const ext_wire_io block_io={send,receive,finish_tx,finish_rx,send16,receive16,
                                  send_block_crc,receive_block};
static bool bulk(void *ctx,const uint8_t *req,size_t n,uint16_t crc) {
    bus *b=ctx;
    uint32_t words[EXT_TX_REQUEST_WORDS];
    assert(b->wide_tx && !b->tx_pending);
    size_t count=ext_tx_request_words16(words,req,n,crc);
    assert(count==(n+5)/2);
    for(size_t i=0;i<count;++i) {
        assert(words[i]<=0xffffu);
        b->tx[b->sent++]=(uint16_t)~words[i];
    }
    return true;
}
static unsigned dispatched;
static ext_rpc_status dispatch(void *ctx,const uint8_t *req,size_t n,
        uint8_t *reply,size_t cap,size_t *len) {
    (void)ctx;
    ++dispatched;
    assert(cap>=n);
    *len=0;
    if(req[3]&EXT_RPC_EXPECT) {
        memcpy(reply,req,n);
        reply[3]=EXT_RPC_RESPONSE;
        *len=n;
    }
    return EXT_RPC_OK;
}
static void roundtrip(unsigned payload,bool wide_f,bool wide_r,bool expect,unsigned mode) {
    const ext_wire_io *io=mode==2?&block_io:mode==1?&pair_io:&byte_io;
    ext_wire_buffers h={0},s={0};
    bus req={.wide_tx=wide_f},slave={.wide_rx=wide_f,.wide_tx=wide_r};
    bus host={.wide_tx=wide_f,.wide_rx=wide_r};
    size_t n=EXT_RPC_HEADER+payload,result=0;
    ext_rpc_header(h.request,0x20,payload,0x42,expect?EXT_RPC_EXPECT:0,0);
    for(unsigned i=0;i<payload;++i) h.request[EXT_RPC_HEADER+i]=(uint8_t)(i*73u+payload);
    assert(send(&req,EXT_WIRE_HELLO0)&&send(&req,EXT_WIRE_HELLO1));
    assert(send(&req,EXT_WIRE_SYNC0)&&send(&req,EXT_WIRE_SYNC1));
    uint16_t crc=0xffff;
    for(size_t i=0;i<n;++i) {
        assert(send(&req,h.request[i]));
        crc=ext_wire_crc_byte(crc,h.request[i]);
    }
    assert(send(&req,(uint8_t)crc)&&send(&req,(uint8_t)(crc>>8))&&finish_tx(&req));
    slave.len=req.sent;
    memcpy(slave.rx,req.tx,req.sent*sizeof req.tx[0]);
    assert(ext_wire_accept(io,&slave));
    unsigned before=dispatched;
    assert(ext_wire_slave(io,&slave,&s,dispatch,NULL));
    assert(dispatched==before+1 && slave.pos==slave.len && !slave.rx_pending && !slave.tx_pending);
    host.len=slave.sent;
    memcpy(host.rx,slave.tx,slave.sent*sizeof slave.tx[0]);
    assert(ext_wire_hello(io,&host));
    assert(ext_wire_host(io,&host,&h,n,&result));
    assert(result==(expect?n:0));
    if(expect) assert(!memcmp(h.reply+EXT_RPC_HEADER,h.request+EXT_RPC_HEADER,payload));
    assert(host.sent==req.sent && host.pos==host.len && !host.rx_pending && !host.tx_pending);
    assert(!memcmp(host.tx,req.tx,req.sent*sizeof req.tx[0]));
    if(mode==2) {
        assert(host.sent_blocks==1 && slave.received_blocks==1u+(payload>=4));
        assert(slave.sent_blocks==(unsigned)expect && host.received_blocks==(unsigned)expect);
    }
    if(mode && !(n&1u)) {
        if(wide_f) assert(host.sent_pairs==req.sent && slave.received_pairs==req.sent);
        if(wide_r) assert(host.received_pairs==slave.sent && slave.sent_pairs==slave.sent);
    }
    /* A CRC-bad request must not dispatch and the CRC-valid report must
     * preserve the first mismatch and OR of all damaged logical bits. */
    bus bad={.wide_rx=wide_f,.wide_tx=wide_r};
    bad.len=req.sent;
    memcpy(bad.rx,req.tx,req.sent*sizeof req.tx[0]);
    const size_t first=4, last=4+n-1; /* HELLO + SYNC, then RPC */
    bad.rx[wide_f?first/2:first]^=0x04u;
    bad.rx[wide_f?last/2:last]^=0x40u << (wide_f && (last&1u)?8u:0u);
    before=dispatched;
    assert(ext_wire_accept(io,&bad));
    assert(!ext_wire_slave(io,&bad,&s,dispatch,NULL));
    assert(dispatched==before && ext_wire_slave_error()==EXT_SLAVE_CRC_BAD);
    bus report={.wide_tx=wide_f,.wide_rx=wide_r};
    report.len=bad.sent;
    memcpy(report.rx,bad.tx,bad.sent*sizeof bad.tx[0]);
    assert(ext_wire_hello(io,&report));
    assert(!ext_wire_host(io,&report,&h,n,&result));
    assert(!result && ext_wire_host_error()==6);
    assert(ext_wire_host_crc_fault()==0x00202402u && ext_wire_host_crc_xor()==0x44u);
    /* Corrupt the report's CRC, not its zero pad. It is now untrusted. */
    const size_t crc_last=2+4+n+1;
    report.rx[wide_r?crc_last/2:crc_last]^=1u << (wide_r && (crc_last&1u)?8u:0u);
    report.pos=report.sent=0;
    assert(ext_wire_hello(io,&report));
    assert(!ext_wire_host(io,&report,&h,n,&result));
    assert(!result && ext_wire_host_error()==5 && !ext_wire_host_crc_fault() && !ext_wire_host_crc_xor());
    if(wide_f) {
        host.pos=host.sent=0;
        assert(ext_wire_hello(io,&host));
        assert(ext_wire_host_tx(io,&host,&h,n,&result,bulk));
        assert(host.sent==req.sent && !memcmp(host.tx,req.tx,req.sent*sizeof req.tx[0]));
        if(n&1u) {
            slave.pos=slave.sent=0;
            slave.rx[slave.len-1]^=0x100u;
            before=dispatched;
            assert(ext_wire_accept(io,&slave));
            assert(!ext_wire_slave(io,&slave,&s,dispatch,NULL));
            assert(dispatched==before && ext_wire_slave_error()==EXT_SLAVE_CRC_READ);
        }
    }
    if(wide_r && expect && (n&1u)) {
        host.pos=host.sent=0;
        host.rx[host.len-1]^=0x100u;
        assert(ext_wire_hello(io,&host));
        assert(!ext_wire_host(io,&host,&h,n,&result));
        assert(!result && ext_wire_host_error()==4);
    }
}
int main(void) {
    test_pairs();
    for(unsigned n=0;n<=EXT_RPC_PAYLOAD;++n)
        for(unsigned mode=0;mode<4;++mode)
            for(unsigned expect=0;expect<2;++expect)
                for(unsigned io_mode=0;io_mode<3;++io_mode)
                    roundtrip(n,mode&1u,mode&2u,expect,io_mode);
    puts("65536 physical pairs, 3096 RPC roundtrips, block/pair/byte parity, DMA, corrupt pad and CRC report: PASS");
}
