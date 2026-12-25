/* On the board the code of fast32 (.fast32) lies over the traces and is there
 * from fast32_load() to fast32_unload() only. Here the same: its sections hold
 * UDF instructions, and tables of bad addresses, whenever it is not loaded,
 * and loading it destroys the traces. */
#pragma once
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

extern uint8_t __start_fast32_text[], __stop_fast32_text[];
extern uint8_t __start_fast32_data[], __stop_fast32_data[];
#if XLAT
extern uint8_t *fast32_test_traces;     /* the arena of the traces, if any */
extern uint32_t fast32_test_traces_size;
uint8_t *fast32_test_traces;
uint32_t fast32_test_traces_size;
#endif
unsigned fast32_test_loads;

void fast32_test_arena(bool in)
{
    static uint8_t *kept;
    const uint32_t text = __stop_fast32_text - __start_fast32_text, data = __stop_fast32_data - __start_fast32_data;
    if (!kept) {
        const uintptr_t from = (uintptr_t)__start_fast32_text & ~4095u;
        const uintptr_t to = ((uintptr_t)__stop_fast32_text + 4095u) & ~4095u;
        if (!(kept = malloc(text + data)) || mprotect((void *)from, to - from, PROT_READ | PROT_WRITE | PROT_EXEC)) {
            perror("fast32_test_arena");
            exit(2);
        }
        memcpy(kept, __start_fast32_text, text);
        memcpy(kept + text, __start_fast32_data, data);
    }
    if (in) {
        ++fast32_test_loads;
        memcpy(__start_fast32_text, kept, text);
        memcpy(__start_fast32_data, kept + text, data);
#if XLAT
        if (fast32_test_traces) memset(fast32_test_traces, 0xDE, fast32_test_traces_size);
#endif
    } else {
        memset(__start_fast32_text, 0xDE, text);
        memset(__start_fast32_data, 0xDE, data);
    }
    __builtin___clear_cache((char *)__start_fast32_text, (char *)__stop_fast32_text);
}
static __attribute__((constructor)) void fast32_test_away(void) { fast32_test_arena(false); }

#if !XLAT
static bool fast32_test_loaded;
static bool fast32_test_here(void)
{
    if (!fast32_test_loaded) fast32_test_arena(fast32_test_loaded = true);
    return true;
}
#endif
