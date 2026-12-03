/* Reference workload capture (PWB2): PSRAM state and SD output.
 * See workload.h and docs/PM32-workload-profile.md. */
#include "workload.h"

#if XLAT_WORKLOAD_PROFILE
#include <stdbool.h>
#include <stdio.h>
#include "ff.h"
#include "../../board_config.h"
#include "../psram_alloc.h"
#include "../psram_layout.h"

extern uint32_t get_uticks(void);

#define WL_OWNER 0xfffcu    /* not a DOS segment: 0xffff JIT, 0xfffe audio, 0xfffd trace */

static wl_state_t *wl;

/* The span table was reset with the UMB map: take a fresh span, with as
 * many IRQ trace slots as fit. */
void workload_reset(void)
{
    wl = NULL;
    for (int traces = (int)WL_TRACES; traces >= 0; --traces) {
        const size_t size = wl_state_size((uint32_t)traces);
        fdos_psram_span *span =
            fdos_native_span_reserve(WL_OWNER, (uint32_t)((size + 1023u) & ~(size_t)1023u));
        if (!span)
            continue;
        wl = (wl_state_t *)((uintptr_t)PSRAM_BASE_ADDR + FDOS_XMS_EMB_BASE_PHYS + span->base);
        memset(wl, 0, offsetof(wl_state_t, trace));
        wl->traces = (uint32_t)traces;
        wl->rng = 0x2545f491u;
        for (int i = 0; i < traces; ++i)
            wl->trace[i].count = wl->trace[i].flags = 0;
        printf("[PWB2] %u bytes in PSRAM, %d IRQ trace slots\n", (unsigned)size, traces);
        return;
    }
    printf("[PWB2] no PSRAM span: capture off\n");
}

void workload_step(uint32_t linear, uint32_t eip, uint16_t cs, uint8_t mode, uint32_t retired,
                   const uint8_t *code, unsigned len)
{
    if (wl)
        wl_note(wl, linear, eip, cs, mode, retired, code, len, get_uticks);
}
void workload_irq(unsigned vector, int guest, uint32_t frame)
{
    if (wl)
        wl_irq(wl, vector, guest, frame, get_uticks);
}
void workload_iret(uint32_t frame)
{
    if (wl)
        wl_iret(wl, frame, get_uticks);
}
void workload_int(unsigned vector, unsigned mode)
{
    if (wl)
        wl_int(wl, vector, mode);
}
void workload_cr0(uint32_t old, uint32_t value)
{
    if (wl)
        wl_cr0(wl, old, value);
}
void workload_io(unsigned port, int out)
{
    if (wl)
        wl_io(wl, port, out);
}
void workload_input(uint32_t us, uint32_t kind, int32_t a, int32_t b, int32_t c, int32_t d)
{
    if (wl)
        wl_input(wl, us, kind, a, b, c, d);
}

static int put(void *ctx, const void *data, size_t size)
{
    UINT written = 0;
    return !size || (f_write((FIL *)ctx, data, (UINT)size, &written) == FR_OK &&
                     written == size);
}

/* At a DOS exit (safe for FatFs): append one frame to workload.bin. */
void workload_dump(uint16_t psp, const char *name)
{
    wl_state_t *const p = wl;
    if (!p)
        return;
    if (p->dispatches) {
        static FIL file;
        const FRESULT open = f_open(&file, SD_DATA_DIR_SLASH "workload.bin",
                                    FA_WRITE | FA_OPEN_APPEND | FA_OPEN_ALWAYS);
        bool ok = false;
        if (open == FR_OK) {
            ok = wl_serialize(p, psp, name, put, &file);
            if (f_close(&file) != FR_OK)
                ok = false;
        }
        if (!ok)
            printf("[PWB2] write failed (open=%d); discard the partial frame\n", (int)open);
    }
    /* Per exit interval; never carry a failed frame into the next one. */
    wl_clear(p);
}
#endif
