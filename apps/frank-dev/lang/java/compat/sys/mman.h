/* frank-dev — no virtual memory: miniJVM runs with its malloc collector (gc_backend
 * "malloc", lang/java/java_frank.c), so the Immix heap's mmap is never called */
#ifndef FRANK_SYS_MMAN_H
#define FRANK_SYS_MMAN_H
#include <stddef.h>
#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_PRIVATE 2
#define MAP_ANONYMOUS 0x20
#define MAP_ANON MAP_ANONYMOUS
#define MAP_FAILED ((void *)-1)
#define MADV_DONTNEED 4
#define mmap(a, n, p, f, fd, o) ((void)(a), (void)(n), (void)(p), (void)(f), (void)(fd), (void)(o), MAP_FAILED)
#define munmap(a, n) ((void)(a), (void)(n), -1)
#define mprotect(a, n, p) ((void)(a), (void)(n), (void)(p), -1)
#define madvise(a, n, h) ((void)(a), (void)(n), (void)(h), -1)
#endif
