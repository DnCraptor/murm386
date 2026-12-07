#pragma once

/* Indices refer to a descending speed table (last is the slowest).
 * The caller advances only after entering a confirmed rate trial. */
typedef enum {
    EXT_RATE_PAIR, EXT_RATE_FORWARD, EXT_RATE_REVERSE, EXT_RATE_LOCKED
} ext_rate_phase;
typedef struct {
    unsigned h, s, s_limit, last;
    ext_rate_phase phase;
} ext_rate_search;

static inline ext_rate_search ext_rate_search_init(unsigned first, unsigned last) {
    return (ext_rate_search){first, first, first, last, EXT_RATE_PAIR};
}
static inline unsigned ext_rate_slower(unsigned index, unsigned last) {
    return index < last ? index + 1u : last;
}
static inline void ext_rate_search_pass(ext_rate_search *r) {
    if (r->phase == EXT_RATE_FORWARD) {
        // Keep the proven forward coordinate; now descend the reverse one.
        r->s = r->s_limit;
        r->phase = EXT_RATE_REVERSE;
    } else {
        r->phase = EXT_RATE_LOCKED;
    }
}
static inline void ext_rate_search_fail(ext_rate_search *r) {
    switch (r->phase) {
    case EXT_RATE_PAIR:
        // Direction unknown. Exclude the failed fast pair, then isolate TX
        // with the slowest reverse rate. Do not retry the original maximum.
        r->h = ext_rate_slower(r->h, r->last);
        r->s_limit = ext_rate_slower(r->s, r->last);
        r->s = r->last;
        r->phase = EXT_RATE_FORWARD;
        break;
    case EXT_RATE_FORWARD:
        r->h = ext_rate_slower(r->h, r->last);
        break;
    case EXT_RATE_REVERSE:
        if (r->s < r->last) {
            ++r->s;
        } else {
            // Even the slow reverse rate failed; the forward probe may
            // have been marginal. Descend that coordinate as well.
            r->h = ext_rate_slower(r->h, r->last);
            r->s = r->last;
            r->phase = EXT_RATE_FORWARD;
        }
        break;
    case EXT_RATE_LOCKED:
        // A previously working pair has failed in real use. Try the next
        // lower pair rather than restarting training at maximum speed.
        r->h = ext_rate_slower(r->h, r->last);
        r->s = ext_rate_slower(r->s, r->last);
        r->s_limit = r->s;
        r->phase = EXT_RATE_PAIR;
        break;
    }
}
