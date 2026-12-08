#pragma once
#include <stdint.h>
uint32_t time_us_32(void);
unsigned get_core_num(void);
void tight_loop_contents(void);
_Noreturn void panic(const char *fmt, ...);
