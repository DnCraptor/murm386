#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Test idx of tools/jitmode/README.md, in tenths of a clock. False: there is
 * no such test. The last one is no time: words that past_cache.h got wrong,
 * times 10. 64 KB of PSRAM at `at` are overwritten. */
bool mem_cost(unsigned idx, uint8_t *at, uint32_t *tenths);
