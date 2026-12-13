#ifndef MURM386_PMAPP_RUNTIME_H
#define MURM386_PMAPP_RUNTIME_H
#include "pmapp_abi.h"
#include "pmapp_image.h"

/* FDOS binding owns process context, DOS files and console/input cleanup.
 * The allocator MUST distinguish physical PSRAM and SRAM (no DOS alias).
 * All callbacks run synchronously on core0, in thread mode. */
enum pmapp_memory { PMAPP_PSRAM, PMAPP_SRAM };
typedef struct {
    void *ctx;
    void *(*alloc)(void *, enum pmapp_memory, size_t);
    void (*free)(void *, void *);
    uintptr_t (*lookup_double)(void *, const char *);
    struct pmapp_services services; /* basic platform callbacks; optional slots may be NULL */
} pmapp_host;

/* area_size is the usable PSRAM size, excluding alignment slack. Caller
 * chooses it after reserving memory for the rest of the firmware. Returns
 * a loader status separately from the APP's return/leave code. */
pmapp_result pmapp_run(const pmapp_host *host, pmapp_read_fn read_at,
                       void *reader, uint32_t file_size, uint32_t area_size,
                       int argc, char **argv, int *exit_code);

/* Assembly entry requires MSP thread mode, no nested APP, and a separate
 * aligned PSP range. leave must be invoked only in APP thread context. */
int pmapp_enter(int (*entry)(pmapp_start *), pmapp_start *start,
                void *top, void *limit);
_Noreturn void pmapp_leave(int code);
#endif
