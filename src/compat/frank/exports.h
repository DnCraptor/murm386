#ifndef MURM386_FRANK_EXPORTS_H
#define MURM386_FRANK_EXPORTS_H

#include <stdint.h>

/* Frank's ET_REL ABI resolves explicitly exported names, never arbitrary
 * firmware symbols. A zero result means the import is not implemented. */
uintptr_t frank_elf_lookup(const char *name);
struct dos_frank_api;
int frank_native_bind(struct dos_frank_api *api);

#endif
