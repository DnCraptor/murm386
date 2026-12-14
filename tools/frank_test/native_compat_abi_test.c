/* Compile-only regression for both public native compatibility headers.
 * Example (Pico SDK ARM compiler, no linking):
 * arm-none-eabi-gcc -mcpu=cortex-m33 -mthumb -std=c11 -c native_compat_abi_test.c
 * Also compile as C++11 or later. Override TEST_OUTER_PACK with 1, 2, 4, 8. */
#include <stdint.h>
#include <stddef.h>
#ifndef TEST_OUTER_PACK
#define TEST_OUTER_PACK 1
#endif
#define ABI_PRAGMA_(x) _Pragma(#x)
#define ABI_PRAGMA(x) ABI_PRAGMA_(x)
ABI_PRAGMA(pack(push, TEST_OUTER_PACK))
struct pack_before { uint8_t byte; uint32_t word; };
#include "../../apps/api/dos_frank.h"
#include "../../apps/api/dos_picomite.h"
struct pack_after { uint8_t byte; uint32_t word; };
#pragma pack(pop)
#ifdef __cplusplus
#define CHECK static_assert
#define ALIGNOF alignof
#else
#define CHECK _Static_assert
#define ALIGNOF _Alignof
#endif
CHECK(sizeof(struct pack_before)==sizeof(struct pack_after), "outer packing size restored");
CHECK(offsetof(struct pack_before,word)==offsetof(struct pack_after,word), "outer packing offset restored");
CHECK(sizeof(dos_frank_key)==8 && ALIGNOF(dos_frank_key)==4, "FRANK key ABI");
CHECK(sizeof(dos_frank_key_event)==4, "FRANK key event ABI");
CHECK(sizeof(dos_frank_time)==24 && ALIGNOF(dos_frank_time)==4, "FRANK RTC ABI");
CHECK(sizeof(pmapp_stat)==12 && offsetof(pmapp_stat,year)==10 && ALIGNOF(pmapp_stat)==4, "PicoMite stat ABI");
CHECK(sizeof(pmapp_dirent)==264 && offsetof(pmapp_dirent,is_dir)==260 && ALIGNOF(pmapp_dirent)==4, "PicoMite dirent ABI");
#if UINTPTR_MAX == UINT32_MAX
CHECK(sizeof(dos_frank_gfx_info)==28 && ALIGNOF(dos_frank_gfx_info)==4, "FRANK gfx ABI");
CHECK(sizeof(dos_frank_api)==260 && ALIGNOF(dos_frank_api)==4, "FRANK table ABI");
CHECK(sizeof(pmapp_video)==24 && ALIGNOF(pmapp_video)==4, "PicoMite video ABI");
CHECK(sizeof(pmapp_start)==36 && ALIGNOF(pmapp_start)==4, "PicoMite start ABI");
CHECK(sizeof(struct pmapp_services)==348 && ALIGNOF(struct pmapp_services)==4, "PicoMite table ABI");
#endif
