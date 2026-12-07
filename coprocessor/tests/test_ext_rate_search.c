#include "ext_rate_search.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    ext_rate_search r = ext_rate_search_init(0, 7);
    assert(r.h == 0 && r.s == 0 && r.phase == EXT_RATE_PAIR);
    ext_rate_search_fail(&r);
    assert(r.h == 1 && r.s == 7 && r.s_limit == 1 && r.phase == EXT_RATE_FORWARD);
    ext_rate_search_fail(&r);
    assert(r.h == 2 && r.s == 7);
    ext_rate_search_pass(&r);
    assert(r.h == 2 && r.s == 1 && r.phase == EXT_RATE_REVERSE);
    ext_rate_search_fail(&r);
    assert(r.h == 2 && r.s == 2);
    ext_rate_search_pass(&r);
    assert(r.phase == EXT_RATE_LOCKED);
    ext_rate_search_fail(&r);
    assert(r.h == 3 && r.s == 3 && r.phase == EXT_RATE_PAIR);
    ext_rate_search_fail(&r);
    assert(r.h == 4 && r.s == 7 && r.s_limit == 4);
    ext_rate_search_pass(&r);
    for (unsigned i = 4; i <= 7; ++i) {
        assert(r.h == 4 && r.s == i && r.phase == EXT_RATE_REVERSE);
        ext_rate_search_fail(&r);
    }
    assert(r.h == 5 && r.s == 7 && r.phase == EXT_RATE_FORWARD);
    // Never wrap back to the maximum, even after arbitrarily many errors.
    for (unsigned i = 0; i < 100; ++i) ext_rate_search_fail(&r);
    assert(r.h == 7 && r.s == 7);
    ext_rate_search_pass(&r);
    while (r.s < r.last) ext_rate_search_fail(&r);
    ext_rate_search_pass(&r);
    ext_rate_search_fail(&r);
    assert(r.h == 7 && r.s == 7 && r.phase == EXT_RATE_PAIR);
    // A clock-limited first candidate is respected.
    r = ext_rate_search_init(5, 7);
    ext_rate_search_fail(&r);
    assert(r.h == 6 && r.s_limit == 6 && r.s == 7);
    puts("EXT rate search: PASS");
}
