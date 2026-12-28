/* On the board the code of fast32 (.fast32) lies over the traces and is there
 * from fast32_load() to fast32_unload() only, in one of its two variants
 * (fast32_variant()). Here the same: its sections hold UDF instructions, and
 * tables of bad addresses, whenever it is not loaded, and loading it destroys
 * the traces. */
#pragma once
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#if XLAT
extern uint8_t *fast32_test_traces;     /* the arena of the traces, if any */
extern uint32_t fast32_test_traces_size;
uint8_t *fast32_test_traces;
uint32_t fast32_test_traces_size;
#endif
unsigned fast32_test_loads;

#define FAST32_SECTION(name) extern uint8_t __start_##name[], __stop_##name[];
FAST32_SECTION(fast32_both) FAST32_SECTION(fast32_text) FAST32_SECTION(fast32_data)
FAST32_SECTION(fast32p_text) FAST32_SECTION(fast32p_data)
static struct { uint8_t *at, *end, *kept; int which; } fast32_test_parts[] = {
    { __start_fast32_both, __stop_fast32_both, NULL, 1 | 2 },
    { __start_fast32_text, __stop_fast32_text, NULL, 1 }, { __start_fast32_data, __stop_fast32_data, NULL, 1 },
    { __start_fast32p_text, __stop_fast32p_text, NULL, 2 }, { __start_fast32p_data, __stop_fast32p_data, NULL, 2 },
};
void fast32_test_arena(int which)       /* 1: flat, 2: with paging, 0: none */
{
    for (unsigned k = 0; k < sizeof(fast32_test_parts) / sizeof(fast32_test_parts[0]); ++k) {
        uint8_t *const at = fast32_test_parts[k].at, *const end = fast32_test_parts[k].end;
        if (!fast32_test_parts[k].kept) {
            const uintptr_t from = (uintptr_t)at & ~4095u, to = ((uintptr_t)end + 4095u) & ~4095u;
            if (!(fast32_test_parts[k].kept = malloc(end - at)) || mprotect((void *)from, to - from, PROT_READ | PROT_WRITE | PROT_EXEC)) {
                perror("fast32_test_arena");
                exit(2);
            }
            memcpy(fast32_test_parts[k].kept, at, end - at);
        }
        if (fast32_test_parts[k].which & which) memcpy(at, fast32_test_parts[k].kept, end - at);
        else memset(at, 0xDE, end - at);
        __builtin___clear_cache((char *)at, (char *)end);
    }
    if (which) {
        ++fast32_test_loads;
#if XLAT
        if (fast32_test_traces) memset(fast32_test_traces, 0xDE, fast32_test_traces_size);
#endif
    }
}
static __attribute__((constructor)) void fast32_test_away(void) { fast32_test_arena(0); }

#if !XLAT
static int fast32_test_loaded;
static bool fast32_test_here(void)
{
    if (!fast32_test_loaded) fast32_test_arena(fast32_test_loaded = 1);
    return true;
}
#define fast32_paged (fast32_test_loaded == 2)
void fast32p_start(void);
void fast32_tables_away(void);
static bool fast32_variant(bool paged)
{
    if (fast32_test_loaded != 1 + paged) {
        fast32_tables_away();
        fast32_test_arena(fast32_test_loaded = 1 + paged);
        if (paged) fast32p_start();
    }
    return true;
}
#endif
