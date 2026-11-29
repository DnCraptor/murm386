#include "click_profile.h"

#include <string.h>
#include "hardware/clocks.h"
#include "pico/time.h"
#include "../config_save.h"

enum { CLICK_COUNT = 4, CLICK_SECONDS = 16, SECOND_US = 1000000 };
#define NO_EVENT UINT32_MAX

typedef struct {
    uint32_t steps, cpu_us, pm_steps, pm_us, pm_pc;
} ClickSecond;

typedef struct {
    uint32_t start, bios_us, callback_us, vram_us, vram_pc;
    uint32_t bulk_bytes, vga_status_reads;
    uint32_t sys_hz;
    int mips_limit;
    unsigned queued;
    bool enabled;
    ClickSecond seconds[CLICK_SECONDS];
} Click;

static Click clicks[CLICK_COUNT];
static unsigned next_click, count;
bool click_profile_recording;

static Click *latest(void)
{
    return &clicks[(next_click + CLICK_COUNT - 1u) % CLICK_COUNT];
}

static Click *current(uint32_t now)
{
    if (!click_profile_recording)
        return NULL;
    Click *click = latest();
    if (now - click->start < CLICK_SECONDS * SECOND_US)
        return click;
    click_profile_recording = false;
    return NULL;
}

void click_profile_start(unsigned queued, bool enabled)
{
    const uint32_t now = time_us_32();
    Click *click = &clicks[next_click];
    memset(click, 0, sizeof(*click));
    click->start = now;
    click->bios_us = click->callback_us = click->vram_us = NO_EVENT;
    click->queued = queued;
    click->enabled = enabled;
    click->sys_hz = clock_get_hz(clk_sys);
    click->mips_limit = config_get_mips_limit();
    next_click = (next_click + 1u) % CLICK_COUNT;
    if (count < CLICK_COUNT)
        ++count;
    click_profile_recording = true;
}

void click_profile_mouse(bool callback)
{
    const uint32_t now = time_us_32();
    Click *click = current(now);
    if (!click)
        return;
    uint32_t *event = callback ? &click->callback_us : &click->bios_us;
    if (*event == NO_EVENT)
        *event = now - click->start;
}

void click_profile_vram(uint32_t pc, uint32_t bulk_bytes)
{
    if (!click_profile_recording)
        return;
    Click *click = latest();
    if (click->vram_us != NO_EVENT && !bulk_bytes)
        return;
    const uint32_t now = time_us_32();
    click = current(now);
    if (!click)
        return;
    if (click->vram_us == NO_EVENT) {
        click->vram_us = now - click->start;
        click->vram_pc = pc;
    }
    click->bulk_bytes += bulk_bytes;
}

void click_profile_vga_status(void)
{
    Click *click = current(time_us_32());
    if (click)
        ++click->vga_status_reads;
}

void click_profile_step(uint32_t before, uint32_t elapsed, uint32_t steps,
                        bool pm32, uint32_t pc)
{
    Click *click = current(before);
    if (!click)
        return;
    ClickSecond *second = &click->seconds[(before - click->start) / SECOND_US];
    second->steps += steps;
    second->cpu_us += elapsed;
    if (pm32) {
        second->pm_steps += steps;
        second->pm_us += elapsed;
        second->pm_pc = pc;
    }
}

bool click_profile_pending(void)
{
    return count != 0;
}

static long event_us(uint32_t us)
{
    return us == NO_EVENT ? -1 : (long)us;
}

void click_profile_dump(void (*emit)(const char *, ...))
{
    for (unsigned i = 0; i < count; ++i) {
        const Click *click = &clicks[(next_click + CLICK_COUNT - count + i) % CLICK_COUNT];
        emit("CLICK %u start_us=%lu sys_hz=%lu mips_milli=%d ps2_queued=%u enabled=%u "
             "bios_us=%ld callback_us=%ld first_pm_vram_us=%ld vram_pc=%08lX bulk_bytes=%lu status_reads=%lu\r\n",
             i + 1u, (unsigned long)click->start, (unsigned long)click->sys_hz,
             click->mips_limit, click->queued, (unsigned)click->enabled,
             event_us(click->bios_us), event_us(click->callback_us), event_us(click->vram_us),
             (unsigned long)click->vram_pc, (unsigned long)click->bulk_bytes,
             (unsigned long)click->vga_status_reads);
        for (unsigned s = 0; s < CLICK_SECONDS; ++s) {
            const ClickSecond *second = &click->seconds[s];
            if (second->steps)
                emit("CLICK %u second=%u steps=%lu cpu_us=%lu pm_steps=%lu pm_us=%lu pm_pc=%08lX\r\n",
                     i + 1u, s, (unsigned long)second->steps, (unsigned long)second->cpu_us,
                     (unsigned long)second->pm_steps, (unsigned long)second->pm_us,
                     (unsigned long)second->pm_pc);
        }
    }
}

void click_profile_clear(void)
{
    count = 0;
    click_profile_recording = false;
}
