#include "ext_wire.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t rx[EXT_RPC_FRAME + 16], tx[EXT_RPC_FRAME + 16];
    size_t len, pos, sent;
} bus;
static bool send(void *opaque, uint8_t tx) {
    bus *b = opaque;
    if (b->sent == sizeof b->tx) return false;
    b->tx[b->sent++] = tx; return true;
}
static bool receive(void *opaque, uint8_t *rx) {
    bus *b = opaque;
    if (b->pos == b->len) return false;
    *rx = b->rx[b->pos++]; return true;
}
static const ext_wire_io io = {.send=send, .receive=receive};
static bool send_request(void *opaque, const uint8_t *request, size_t n, uint16_t crc) {
    if (!send(opaque, EXT_WIRE_SYNC0) || !send(opaque, EXT_WIRE_SYNC1)) return false;
    for (size_t i = 0; i < n; ++i) if (!send(opaque, request[i])) return false;
    return send(opaque, (uint8_t)crc) && send(opaque, (uint8_t)(crc >> 8));
}
static bool fail_request(void *opaque, const uint8_t *request, size_t n, uint16_t crc) {
    (void)request; (void)n; (void)crc;
    assert(send(opaque, EXT_WIRE_SYNC0));
    return false;
}
static unsigned calls;
static ext_rpc_status handler(void *ctx, const uint8_t *in, size_t n, uint8_t *out, size_t *len) {
    (void)ctx; ++calls;
    if (out) { memcpy(out, in, n); *len = n; }
    return EXT_RPC_OK;
}
static ext_rpc_status write_handler(void *ctx, const uint8_t *in, size_t n, uint8_t *out, size_t *len) {
    (void)ctx; (void)in; (void)n; (void)out; (void)len; ++calls; return EXT_RPC_OK;
}
static ext_rpc_status dispatch(void *ctx, const uint8_t *req, size_t n, uint8_t *reply, size_t cap, size_t *len) {
    static const ext_rpc_entry table[] = {{0x20, 0, 128, 128, handler}, {0x21, 0, 128, 0, write_handler}};
    return ext_rpc_dispatch(table, 2, ctx, req, n, reply, cap, len);
}
static size_t request(bus *s, const ext_wire_buffers *b, size_t n) {
    s->rx[0] = EXT_WIRE_HELLO0; s->rx[1] = EXT_WIRE_HELLO1;
    s->rx[2] = EXT_WIRE_SYNC0; s->rx[3] = EXT_WIRE_SYNC1;
    memcpy(s->rx+4,b->request,n);
    uint16_t crc = 0xffff;
    for (size_t i=0; i<n; ++i) crc=ext_wire_crc_byte(crc,b->request[i]);
    ext_put16(s->rx+4+n,crc);
    s->len=n+6;
    return s->len;
}
static void roundtrip(uint8_t fn, unsigned len, bool expect, unsigned status, unsigned reply_payload) {
    ext_wire_buffers h={0}, s={0}; bus slave={0}, host={0}; size_t rlen=0;
    ext_rpc_header(h.request,fn,len,0xe9,expect?EXT_RPC_EXPECT:0,0);
    for(unsigned i=0;i<len;++i) h.request[EXT_RPC_HEADER+i]=(uint8_t)(i*29u+3u);
    size_t n=EXT_RPC_HEADER+len, phase=request(&slave,&h,n);
    unsigned before=calls;
    bool accepted = expect || fn==0x21;
    assert(ext_wire_accept(&io,&slave));
    assert(ext_wire_slave(&io,&slave,&s,dispatch,NULL)==accepted);
    assert(calls==before+((fn==0x20&&expect)||fn==0x21));
    memcpy(host.rx,slave.tx,slave.sent); host.len=slave.sent;
    assert(ext_wire_hello(&io,&host));
    assert(ext_wire_host(&io,&host,&h,n,&rlen)==accepted);
    assert(host.sent==phase);
    assert(!memcmp(host.tx,slave.rx,phase));
    // The optional bulk sender must be byte-identical, including CRC.
    host.pos = host.sent = 0;
    assert(ext_wire_hello(&io,&host));
    assert(ext_wire_host_tx(&io,&host,&h,n,&rlen,send_request)==accepted);
    assert(host.sent==phase && !memcmp(host.tx,slave.rx,phase));
    bus failed=host;
    failed.sent=failed.pos=0;
    size_t failed_len=99;
    assert(!ext_wire_host_tx(&io,&failed,&h,n,&failed_len,fail_request));
    assert(failed_len==0 && failed.sent==1 && failed.pos==0 && ext_wire_host_error()==1);
    if (accepted && expect) {
        assert(rlen==EXT_RPC_HEADER+reply_payload);
        assert((unsigned)((h.reply[3]&EXT_RPC_STATUS_MASK)>>EXT_RPC_STATUS_SHIFT)==status);
        assert(!memcmp(h.reply+EXT_RPC_HEADER,h.request+EXT_RPC_HEADER,reply_payload));
    } else assert(rlen==0);
    if(accepted) {
        host.pos=host.sent=0; host.rx[host.len-1]^=1;
        assert(ext_wire_hello(&io,&host));
        assert(!ext_wire_host(&io,&host,&h,n,&rlen)&&rlen==0);
        assert(ext_wire_host_error()==5);
        host.rx[host.len-1]^=1;
        size_t total=host.len;
        for(size_t i=0;i<total;++i) {
            host.pos=host.sent=0; host.len=i;
            bool ready=ext_wire_hello(&io,&host);
            assert(!ready || (!ext_wire_host(&io,&host,&h,n,&rlen)&&rlen==0));
        }
        before=calls;
        for(size_t i=0;i<phase;++i) {
            slave.pos=slave.sent=0; slave.len=i;
            bool ready=ext_wire_accept(&io,&slave);
            assert(!ready || !ext_wire_slave(&io,&slave,&s,dispatch,NULL));
        }
        assert(calls==before);
        slave.pos=slave.sent=0; slave.len=phase; slave.rx[phase-1]^=1;
        assert(ext_wire_accept(&io,&slave));
        assert(!ext_wire_slave(&io,&slave,&s,dispatch,NULL));
        assert(calls==before);
        assert(slave.tx[4]==EXT_WIRE_BAD_CRC && slave.tx[5]==n);
        host=(bus){0};
        memcpy(host.rx,slave.tx,slave.sent); host.len=slave.sent;
        assert(ext_wire_hello(&io,&host));
        assert(!ext_wire_host(&io,&host,&h,n,&rlen) && !rlen);
        assert(ext_wire_host_error()==6 && ext_wire_host_crc_fault()==0xff000000u);
        assert(ext_wire_host_crc_xor()==0);
        // Restore CRC, corrupt a request byte without changing its length.
        slave.rx[phase-1]^=1;
        slave.rx[4]^=1;
        slave.rx[phase-3]^=0x80;
        slave.pos=slave.sent=0;
        assert(ext_wire_accept(&io,&slave));
        assert(!ext_wire_slave(&io,&slave,&s,dispatch,NULL));
        assert(calls==before);
        host=(bus){0};
        memcpy(host.rx,slave.tx,slave.sent); host.len=slave.sent;
        assert(ext_wire_hello(&io,&host));
        assert(!ext_wire_host(&io,&host,&h,n,&rlen) && !rlen);
        assert(ext_wire_host_error()==6);
        assert(ext_wire_host_crc_fault()==(((uint32_t)fn<<16) | ((uint32_t)(fn^1u)<<8) | 2u));
        assert(ext_wire_host_crc_xor()==0x81u);
        // A corrupt return diagnostic must not be trusted.
        host.pos=host.sent=0; host.rx[host.len-1]^=1;
        assert(ext_wire_hello(&io,&host));
        assert(!ext_wire_host(&io,&host,&h,n,&rlen) && !rlen);
        assert(ext_wire_host_error()==5 && !ext_wire_host_crc_fault());
        assert(ext_wire_host_crc_xor()==0);
    }
}
static void test_slave_stages(void) {
    ext_wire_buffers h={0}, s={0}; bus base={0};
    ext_rpc_header(h.request,0x20,1,1,EXT_RPC_EXPECT,0);
    h.request[EXT_RPC_HEADER]=0x7a;
    size_t total=request(&base,&h,EXT_RPC_HEADER+1);
    for(size_t n=2;n<total;++n) {
        bus b=base; b.len=n;
        assert(ext_wire_accept(&io,&b));
        assert(!ext_wire_slave(&io,&b,&s,dispatch,NULL));
        unsigned stage=n<4 ? EXT_SLAVE_SYNC : n<8 ? EXT_SLAVE_HEADER :
                       n<9 ? EXT_SLAVE_BODY : EXT_SLAVE_CRC_READ;
        assert(ext_wire_slave_error()==stage);
    }
    bus b=base; b.rx[2]^=1;
    assert(ext_wire_accept(&io,&b));
    assert(!ext_wire_slave(&io,&b,&s,dispatch,NULL));
    assert(ext_wire_slave_error()==EXT_SLAVE_SYNC);
    b=base; b.rx[5]=129;
    assert(ext_wire_accept(&io,&b));
    assert(!ext_wire_slave(&io,&b,&s,dispatch,NULL));
    assert(ext_wire_slave_error()==EXT_SLAVE_LENGTH);
    b=base; b.rx[total-1]^=1;
    assert(ext_wire_accept(&io,&b));
    assert(!ext_wire_slave(&io,&b,&s,dispatch,NULL));
    assert(ext_wire_slave_error()==EXT_SLAVE_CRC_BAD);
    b=base;
    assert(ext_wire_accept(&io,&b)); b.sent=sizeof b.tx;
    assert(!ext_wire_slave(&io,&b,&s,dispatch,NULL));
    assert(ext_wire_slave_error()==EXT_SLAVE_SEND);
    b=base;
    assert(ext_wire_accept(&io,&b));
    assert(ext_wire_slave(&io,&b,&s,dispatch,NULL));
    assert(ext_wire_slave_error()==0);
}
static void test_crc_fold(void) {
    for (unsigned c = 0; c < 65536u; ++c) {
        for (unsigned b = 0; b < 256u; ++b) {
            uint16_t ref = (uint16_t)(c ^ (b << 8));
            for (unsigned i = 0; i < 8; ++i)
                ref = (uint16_t)((ref << 1) ^ ((ref & 0x8000u) ? 0x1021u : 0u));
            assert(ext_wire_crc_byte((uint16_t)c, (uint8_t)b) == ref);
        }
    }
}
int main(void) {
    test_crc_fold();
    test_slave_stages();
    uint16_t crc=0xffff; const char *test="123456789";
    for (;*test;++test) crc=ext_wire_crc_byte(crc,(uint8_t)*test);
    assert(crc==0x29b1);
    bus b={0};
    assert(!ext_wire_hello(&io,&b)); // absent peer
    b=(bus){.rx={EXT_WIRE_HELLO0,0xff},.len=2};
    assert(!ext_wire_accept(&io,&b) && b.sent==0);
    b=(bus){.rx={EXT_WIRE_HELLO0,EXT_WIRE_HELLO1},.len=2};
    assert(ext_wire_accept(&io,&b) && b.sent==2 && b.tx[0]==EXT_WIRE_READY0 && b.tx[1]==EXT_WIRE_READY1);
    for(unsigned n=0;n<=128;++n) {
        roundtrip(0x20,n,true,EXT_RPC_OK,n);
        roundtrip(0x21,n,false,EXT_RPC_OK,0);
    }
    roundtrip(0x21,5,true,EXT_RPC_OK,0);
    roundtrip(0xfe,0,true,EXT_RPC_NO_FUNCTION,0);
    roundtrip(0xfe,0,false,EXT_RPC_NO_FUNCTION,0);
    roundtrip(0x20,0,false,EXT_RPC_REPLY_REQUIRED,0);
    puts("EXT2 HELLO/READY, roundtrip, max frames, errors, CRC and truncation OK");
}
