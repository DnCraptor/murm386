#ifndef __NATIVE_DOS_GP_API__
#define __NATIVE_DOS_GP_API__

/* Address of directly mapped guest memory on QSPI PSRAM builds. */
#ifndef DOS_GUEST_RAM_BASE
#define DOS_GUEST_RAM_BASE (0x11000000ul)
#endif

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dos_guest_memory_api {
    void *(*map)(uint32_t linear);
    uint32_t (*linear)(const void *ptr);
    void *(*alloc_low)(size_t size);
    void (*free_low)(void *ptr);
    void (*read)(uint32_t linear, void *dst, size_t size);
    void (*write)(uint32_t linear, const void *src, size_t size);
} dos_guest_memory_api;

#ifdef NATIVE_DOS_EZ_XIP
#ifndef DOS_OS_API_SYS_TABLE_BASE
#define DOS_OS_API_SYS_TABLE_BASE ((void *)(0x10100000ul))
#endif

static inline const dos_guest_memory_api *dos_guest_memory(void) {
    const unsigned long *table = (const unsigned long *)DOS_OS_API_SYS_TABLE_BASE;
    return (const dos_guest_memory_api *)(uintptr_t)table[121];
}

/* Look up shared buffers from native process code. Pageable addresses have
   no stable pointer. Use dos_phys_* for ordinary guest memory such as the PSP. */
static inline void *dos_guest_linear_ptr(uint32_t linear) {
    return dos_guest_memory()->map(linear);
}
#else

inline static void* dos_guest_linear_ptr(uint32_t linear) {
    return (void*)(uintptr_t)(DOS_GUEST_RAM_BASE + linear);
}
#endif

inline static void* dos_guest_far_ptr(uint16_t seg, uint16_t off) {
    return dos_guest_linear_ptr(((uint32_t)seg << 4) + off);
}

#ifdef __cplusplus
}
#endif

#endif
