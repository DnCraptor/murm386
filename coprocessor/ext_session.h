#pragma once
#include "ext_wire.h"
#include <string.h>

/* Stop-and-wait guest sequence, independent of transport training tags.
 * Core 1 owns this state. Discovery/HELLO must never clear it. A new
 * physical SLAVE boot starts inactive; only an explicit BEGIN opens it. */
typedef struct {
    uint8_t active, last_tag, last_fn, last_len, last_status;
    uint8_t result[EXT_RPC_PAYLOAD];
} ext_session;

enum { EXT_SESSION_INFO_BYTES=5 };

static inline bool ext_session_control_fn(uint8_t fn) {
    return fn>=EXT_WIRE_SESSION_BEGIN && fn<=EXT_WIRE_SESSION_RESULT;
}

static inline ext_rpc_status ext_session_control(ext_session *s,
    const uint8_t *req,size_t n,uint8_t *reply,size_t cap,size_t *out) {
    *out=0;
    if (n<EXT_RPC_HEADER || n!=EXT_RPC_HEADER+(size_t)req[1] ||
        req[3]!=EXT_RPC_EXPECT || cap<EXT_RPC_HEADER) return EXT_RPC_BAD_FRAME;
    uint8_t fn=req[0],len=0;
    const uint8_t *p=req+EXT_RPC_HEADER;
    uint8_t *r=reply+EXT_RPC_HEADER;
    switch (fn) {
    case EXT_WIRE_SESSION_BEGIN:
        /* Mode 0: untracked standalone benchmark. Mode 1: guest session.
         * A lost BEGIN ACK can be repeated before any guest operation. */
        if (req[1]!=1 || p[0]>1) return EXT_RPC_BAD_ARGUMENT;
        s->active=p[0];s->last_tag=0;s->last_fn=0;s->last_len=0;s->last_status=0;
        break;
    case EXT_WIRE_SESSION_QUERY:
        if (req[1] || cap<EXT_RPC_HEADER+EXT_SESSION_INFO_BYTES) return EXT_RPC_BAD_ARGUMENT;
        r[0]=s->active;r[1]=s->last_tag;r[2]=s->last_fn;r[3]=s->last_len;r[4]=s->last_status;
        len=EXT_SESSION_INFO_BYTES;
        break;
    case EXT_WIRE_SESSION_RESULT:
        if (req[1]!=2 || !s->active || !s->last_fn || p[0]!=s->last_tag ||
            p[1]!=s->last_fn || s->last_status || cap<(size_t)EXT_RPC_HEADER+s->last_len)
            return EXT_RPC_BAD_ARGUMENT;
        len=s->last_len;
        if (len) memcpy(r,s->result,len);
        break;
    default: return EXT_RPC_NO_FUNCTION;
    }
    ext_rpc_header(reply,fn,len,req[2],EXT_RPC_RESPONSE,EXT_RPC_OK);
    *out=EXT_RPC_HEADER+len;
    return EXT_RPC_OK;
}

/* GET_INFO is read-only qualification, not a guest operation. */
static inline bool ext_session_accept(const ext_session *s,const uint8_t *req,size_t n) {
    return !s->active || (n>=EXT_RPC_HEADER && req[3]==EXT_RPC_EXPECT && n==EXT_RPC_HEADER+(size_t)req[1] &&
           req[2]==(uint8_t)(s->last_tag+1u));
}
static inline void ext_session_commit(ext_session *s,const uint8_t *reply,size_t n) {
    if (!s->active || n<EXT_RPC_HEADER || n>EXT_RPC_FRAME || reply[1]!=n-EXT_RPC_HEADER) return;
    s->last_tag=reply[2];s->last_fn=reply[0];s->last_len=reply[1];
    s->last_status=(reply[3]&EXT_RPC_STATUS_MASK)>>EXT_RPC_STATUS_SHIFT;
    if (s->last_len) memcpy(s->result,reply+EXT_RPC_HEADER,s->last_len);
}
