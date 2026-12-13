#ifndef NATIVE_EZ_FRANK_RUNTIME_H
#define NATIVE_EZ_FRANK_RUNTIME_H

#include <stdint.h>

/* Optional library entry point, imported using the ordinary named relocation.
 * A converter-generated __ez_start(argc, argv) passes a pointer to this
 * descriptor in r2 and tail-calls EZ_FRANK_START_SYMBOL. All nonzero address
 * fields are native pointers after ordinary EZ ABS32 relocations, not RVAs.
 * No loader metadata or special EZ header fields are required. */
#define EZ_FRANK_START_SYMBOL "__ez_frank_start_v1"
#define EZ_FRANK_STACK_SIZE (64u * 1024u)

struct ez_frank_runtime_v1 {
    uint32_t main_addr;
    uint32_t init_addr;
    uint32_t fini_addr;
    uint32_t preinit_array_addr;
    uint32_t preinit_array_count;
    uint32_t init_array_addr;
    uint32_t init_array_count;
    uint32_t fini_array_addr;
    uint32_t fini_array_count;
};

#if defined(__cplusplus)
static_assert(sizeof(struct ez_frank_runtime_v1) == 36, "FRANK runtime v1 size");
#else
_Static_assert(sizeof(struct ez_frank_runtime_v1) == 36, "FRANK runtime v1 size");
#endif

#endif
