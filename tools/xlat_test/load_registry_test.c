/* Standalone host test for loaded-range registration. */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#define XLAT_LOG 1
enum { XLAT_LOAD_EXEC, XLAT_LOAD_OVERLAY, XLAT_LOAD_READ };
#include "../../src/fdos/xlat/xlat_load_registry.h"

int main(void)
{
    xlat_load_reset();
    assert(!xlat_load_target(0x10000));
    xlat_load_register(0x103ff, 2, XLAT_LOAD_READ);
    assert(xlat_load_target(0x103ff) && xlat_load_target(0x10400));
    assert(!xlat_load_target(0x103fe) && !xlat_load_target(0x10401));
    assert((xlat_load_pages[0x103ff >> 13] & (1u << ((0x103ff >> 10) & 7u))) != 0);
    assert((xlat_load_pages[0x10400 >> 13] & (1u << ((0x10400 >> 10) & 7u))) != 0);
    xlat_load_register(0x10400, 4, XLAT_LOAD_OVERLAY);
    assert(!xlat_load_target(0x103ff) && xlat_load_target(0x10403));
    load_forget(0x10402, 1);
    assert(!xlat_load_target(0x10400));
    xlat_load_exec(0x20000, 0x100, 0x20000020u);
    assert(xlat_load_exec_pending && loaded_key == 0x20000020u);
    for (unsigned i = 0; i < 64; ++i)
        xlat_load_register(0x30000 + 0x100u*i, 16, XLAT_LOAD_READ);
    assert(xlat_load_exec_pending && !xlat_load_target(0x30000));
    assert(xlat_load_target(0x33f00));
    assert(load_dropped == 48);
    load_forget(0x200ff, 1);
    assert(!xlat_load_exec_pending);
    xlat_load_register(0xffff0, 17, XLAT_LOAD_READ);
    assert(!xlat_load_target(0xffff0));
    xlat_load_register(0xffff0, 16, XLAT_LOAD_READ);
    assert(xlat_load_target(0xfffff));
    xlat_load_reset();
    for (unsigned i = 0; i < sizeof(xlat_load_pages); ++i)
        assert(!xlat_load_pages[i]);
    assert(!xlat_load_target(0x33f00) && !xlat_load_exec_pending);
    /* Counters the cache logs; this test does not read them. */
    (void)load_consumed; (void)load_deferred; (void)load_attempted;
    (void)load_regions; (void)load_us;
    puts("loaded range registry: OK");
    return 0;
}
