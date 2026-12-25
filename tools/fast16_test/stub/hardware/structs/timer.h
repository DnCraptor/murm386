/* The microsecond timer: a word of memory (generated code reads it too),
 * moved by the harness. */
#pragma once
#include <stdint.h>
typedef struct { volatile uint32_t timerawl; } timer_hw_t;
extern timer_hw_t stub_timer;
#define timer_hw (&stub_timer)
