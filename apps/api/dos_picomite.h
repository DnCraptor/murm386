#ifndef MURM386_DOS_PICOMITE_H
#define MURM386_DOS_PICOMITE_H
/* ABI declarations adapted from pmimg.h and pmdouble.h, PicoMite SDK,
 * Copyright (c) 2026 Peter Mather. MIT License.
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 * Reference: frank-dev ab53dbd5, third_party/picomite/loader/pmimg.h.
 */
#include <stdint.h>
#include <stddef.h>
#include "dos_api_version.h"

/* Public ARM ABI must not inherit packed DOS/on-disk structure settings.
 * Preserve the includer's packing; 8 also preserves host pointer alignment. */
#pragma pack(push, 8)

typedef struct { uint8_t *fb; uint32_t width, height, pitch, bpp, copies; } pmapp_video;
typedef struct { uint32_t size; uint8_t is_dir, month, day, hour, minute, second; uint16_t year; } pmapp_stat;
typedef struct { char name[256]; uint32_t size; uint8_t is_dir; } pmapp_dirent;
/* PicoMite file_open flags (FatFs-style negative result codes). */
enum { DOS_PICOMITE_O_READ=1, DOS_PICOMITE_O_WRITE=2,
       DOS_PICOMITE_O_CREATE=4, DOS_PICOMITE_O_APPEND=8 };
struct pmapp_services {
    uint32_t version, size;
    void (*con_putc)(int); void (*con_puts)(const char *); int (*con_getc)(void); void (*con_screen)(int);
    uint64_t (*micros)(void); void (*delay_us)(uint32_t); void (*datetime)(int [6]);
    int (*poll)(void); void (*leave)(int); uint32_t (*cpu_hz)(void); int (*break_take)(void);
    void *(*alloc)(uint32_t); void (*release)(void *);
    void *(*mem_copy)(void *, const void *, size_t); void *(*mem_fill)(void *, int, size_t);
    void *(*mem_move)(void *, const void *, size_t); const char *(*io_error)(void);
    uint32_t (*psram_size)(void);
    int (*file_open)(const char *, int); int (*file_close)(int);
    int32_t (*file_read)(int, void *, uint32_t); int32_t (*file_write)(int, const void *, uint32_t);
    int (*file_seek)(int, uint32_t); int32_t (*file_tell)(int); int32_t (*file_size)(int);
    int (*file_sync)(int); int (*file_truncate)(int); int (*file_remove)(const char *);
    int (*file_rename)(const char *, const char *); int (*file_stat)(const char *, pmapp_stat *);
    int (*dir_make)(const char *); int (*dir_open)(const char *); int (*dir_read)(int, pmapp_dirent *);
    int (*dir_close)(int); int (*dir_change)(const char *); int (*dir_current)(char *, uint32_t);
    int (*video_mode)(int, int, pmapp_video *); int (*video_palette)(int, int, const uint8_t *); void (*video_wait)(void);
    int (*keys_held)(int [7]); int (*keys_raw)(uint8_t [8]); int (*gamepad)(int, int *, int *);
    int (*audio_start)(void (*)(int16_t *, uint32_t)); void (*audio_stop)(void);
    void (*audio_lock)(void); void (*audio_unlock)(void);
    int (*mouse)(int [4]); void (*mouse_set)(int, int); int (*gamepad_axes)(int, int [6]);
    int (*pin_setup)(int, int, int); int (*pin_read)(int); void (*pin_write)(int, int);
    int (*adc_read)(int, uint32_t *); int (*pwm_set)(int, uint32_t, uint32_t); int (*pwm_stop)(int);
    int (*bus_pins)(int, int, int, int, int); int (*i2c_open)(int, int, int); int (*i2c_close)(int);
    int (*i2c_xfer)(int, int, const uint8_t *, uint32_t, uint8_t *, uint32_t, int);
    int (*spi_open)(int, uint32_t, int); int (*spi_close)(int); int (*spi_xfer)(int, const uint8_t *, uint8_t *, uint32_t);
    int (*com_open)(int, uint32_t, int, int, int, uint32_t); int (*com_close)(int);
    int (*com_write)(int, const uint8_t *, uint32_t); int (*com_read)(int, uint8_t *, uint32_t);
    int (*com_avail)(int); int (*com_connected)(int);
    const void *const *doubles;
    int (*datetime_set)(const int [6]); void (*watchdog)(int);
    int (*net_poll)(void); int (*net_join)(const char *, const char *); int (*net_leave)(void);
    int (*net_ifconfig)(uint8_t [16]); int (*net_dns)(const char *, uint8_t [4]);
    int (*sock_open)(int); int (*sock_bind)(int, int); int (*sock_connect)(int, const uint8_t [4], int);
    int (*sock_listen)(int, int); int (*sock_accept)(int, uint8_t [4], int *);
    int (*sock_send)(int, const uint8_t *, int, const uint8_t *, int);
    int (*sock_recv)(int, uint8_t *, int, uint8_t *, int *); int (*sock_state)(int); int (*sock_close)(int);
};
typedef struct {
    const struct pmapp_services *svc; int argc; char **argv; void *heap;
    uint32_t heap_size, base; void *heap2; uint32_t heap2_size; const void *basic;
} pmapp_start;
#pragma pack(pop)
#define PMAPP_DOUBLE_LIST(X) \
 X(__aeabi_dadd) X(__aeabi_dsub) X(__aeabi_drsub) X(__aeabi_dmul) X(__aeabi_ddiv) \
 X(__aeabi_dcmpeq) X(__aeabi_dcmplt) X(__aeabi_dcmple) X(__aeabi_dcmpge) X(__aeabi_dcmpgt) X(__aeabi_dcmpun) \
 X(__aeabi_i2d) X(__aeabi_ui2d) X(__aeabi_l2d) X(__aeabi_ul2d) \
 X(__aeabi_d2iz) X(__aeabi_d2uiz) X(__aeabi_d2lz) X(__aeabi_d2ulz) X(__aeabi_d2f) X(__aeabi_f2d) \
 X(sqrt) X(sin) X(cos) X(tan) X(asin) X(atan) X(atan2) X(sinh) X(cosh) X(tanh) \
 X(exp) X(exp2) X(log) X(log10) X(pow) X(hypot) X(ldexp) X(fmod) X(floor) X(trunc) X(round) X(sincos)
enum dos_picomite_double_slot {
#define DOS_PM_DOUBLE_SLOT(n) DOS_PICOMITE_DOUBLE_##n,
    PMAPP_DOUBLE_LIST(DOS_PM_DOUBLE_SLOT)
#undef DOS_PM_DOUBLE_SLOT
    DOS_PICOMITE_DOUBLE_COUNT
};
#if UINTPTR_MAX == UINT32_MAX
#ifdef __cplusplus
#define PMAPP_ABI_ASSERT static_assert
#else
#define PMAPP_ABI_ASSERT _Static_assert
#endif
PMAPP_ABI_ASSERT(sizeof(struct pmapp_services)==348 && offsetof(struct pmapp_services,doubles)==280 &&
               offsetof(struct pmapp_services,file_open)==80 && offsetof(struct pmapp_services,video_mode)==152 &&
               offsetof(struct pmapp_services,sock_close)==344, "APP services ABI");
PMAPP_ABI_ASSERT(sizeof(pmapp_start)==36 && offsetof(pmapp_start, basic)==32, "APP start ABI");
PMAPP_ABI_ASSERT(sizeof(pmapp_video)==24 && sizeof(pmapp_stat)==12 && sizeof(pmapp_dirent)==264, "APP data ABI");
#undef PMAPP_ABI_ASSERT
#endif

/* Native DOS API extension, originally PicoMite (pmimg.h).
 * The layout is shared with APP; in a native process unsupported services
 * and APP-only leave/alloc/release are NULL. Use native exit/malloc/free.
 * A callback from audio_start runs in IRQ context, never call services there.
 * The two graphics APIs share one video lease and use different pixel layouts. */
#ifndef DOS_OS_API_SYS_TABLE_BASE
#define DOS_OS_API_SYS_TABLE_BASE ((void *)(0x10100000ul))
#endif
static inline const struct pmapp_services *dos_picomite(void)
{
    const unsigned long *table=(const unsigned long *)DOS_OS_API_SYS_TABLE_BASE;
    typedef const struct pmapp_services *(*get_fn)(void);
    get_fn get=(get_fn)(uintptr_t)table[125];
    return get ? get() : NULL;
}
#endif
