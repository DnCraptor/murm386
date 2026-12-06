#include "ext_rpc.h"

ext_rpc_status ext_rpc_dispatch(const ext_rpc_entry *table, size_t count,
    void *ctx, const uint8_t *request, size_t request_len,
    uint8_t *reply, size_t reply_capacity, size_t *reply_len) {
    if (!reply_len) return EXT_RPC_BAD_ARGUMENT;
    *reply_len = 0;
    if (!request || request_len < EXT_RPC_HEADER || request_len > EXT_RPC_FRAME ||
        (request[6] & ~EXT_RPC_EXPECT) || request[7] ||
        ext_get16(request + 2) != request_len - EXT_RPC_HEADER)
        return EXT_RPC_BAD_FRAME;
    const uint16_t fn = ext_get16(request), tag = ext_get16(request + 4);
    const size_t len = request_len - EXT_RPC_HEADER;
    const int expect = (request[6] & EXT_RPC_EXPECT) != 0;
    if (expect && (!reply || reply_capacity < EXT_RPC_HEADER)) return EXT_RPC_NO_SPACE;
    const ext_rpc_entry *entry = NULL;
    for (size_t i = 0; i < count; ++i)
        if (table[i].function == fn) { entry = &table[i]; break; }
    ext_rpc_status status;
    size_t n = 0;
    if (!entry) status = EXT_RPC_NO_FUNCTION;
    else if (len < entry->min_len || len > entry->max_len) status = EXT_RPC_BAD_LENGTH;
    else if (entry->max_reply && !expect) status = EXT_RPC_REPLY_REQUIRED;
    else if (expect && reply_capacity < EXT_RPC_HEADER + (size_t)entry->max_reply)
        return EXT_RPC_NO_SPACE;
    else {
        status = entry->call(ctx, request + EXT_RPC_HEADER, len,
                             expect ? reply + EXT_RPC_HEADER : NULL, &n);
        if (n > entry->max_reply) { status = EXT_RPC_BAD_LENGTH; n = 0; }
    }
    if (expect) {
        if (status != EXT_RPC_OK) n = 0;
        ext_rpc_header(reply, fn, (uint16_t)n, tag, EXT_RPC_RESPONSE, (uint8_t)status);
        *reply_len = EXT_RPC_HEADER + n;
    }
    return status;
}
