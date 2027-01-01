/* A large command of the firmware (src/fdc): memory from the pool of XMS and
 * a stack there. In task.c. */
#ifndef FDOS_NATIVE_TOOL_H
#define FDOS_NATIVE_TOOL_H
#include <stddef.h>
#include <stdint.h>

/* realloc() for this owner; a size of 0 frees. NULL: there is no more. */
void *fdos_tool_realloc(uint16_t owner, void *ptr, size_t size);
void fdos_tool_end(uint16_t owner);     /* all of it is free again */
uint32_t fdos_tool_memory(void);        /* the largest free block */

/* What is free of the stack that fdos_tool_run() left */
typedef struct { uintptr_t top, bottom; } fdos_tool_stack;
int fdos_tool_run(void *stack, size_t size, fdos_tool_stack *outside,
                  int (*body)(void *), void *opaque);
/* From there: a call on the stack outside */
int fdos_tool_outside(const fdos_tool_stack *outside, int (*body)(void *), void *opaque);
#endif
