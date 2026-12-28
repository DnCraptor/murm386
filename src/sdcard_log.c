/* The log of the SD card, see sdcard_log.h */
#include "sdcard_log.h"

#if SDCARD_STATS
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "board_config.h"
#include "ff.h"
#include "diskio.h"
#include "sdcard.h"
#include "hardware/clocks.h"
#include "hardware/timer.h"

static char text[1536];
static unsigned length;
static FIL file;
static uint32_t started;

static void __attribute__((format(printf, 1, 2))) line(const char *format, ...)
{
    va_list v;
    va_start(v, format);
    const int n = vsnprintf(text + length, sizeof(text) - length, format, v);
    va_end(v);
    if (n > 0) length += (unsigned)n < sizeof(text) - length ? (unsigned)n : sizeof(text) - length - 1u;
}

static void save(void)
{
    UINT done;
    if (f_open(&file, SD_DATA_DIR_SLASH "sdcard.log", FA_WRITE | FA_OPEN_APPEND | FA_OPEN_ALWAYS) == FR_OK) {
        f_write(&file, text, length, &done);
        f_close(&file);
    }
    length = 0;
}

static uint32_t each(uint32_t sum, uint32_t n) { return n ? (sum + n / 2u) / n : 0; }

static void count_line(const char *what, const sdcard_count_t *c)
{
    if (!c->n) return;
    line("  %-12s %7lu x %5lu us: writes before %4lu, ready %4lu, data comes %4lu, rest %4lu; %lu sectors, %lu ms, longest %lu us, 3 ms and more: %lu, %lu ms\r\n",
         what, (unsigned long)c->n, (unsigned long)each(c->us, c->n), (unsigned long)each(c->busy_us, c->n),
         (unsigned long)each(c->ready_us, c->n), (unsigned long)each(c->token_us, c->n),
         (unsigned long)each(c->us - c->busy_us - c->ready_us - c->token_us, c->n),
         (unsigned long)c->sectors, (unsigned long)(c->us / 1000u), (unsigned long)c->max_us,
         (unsigned long)c->slow, (unsigned long)(c->slow_us / 1000u));
}

static void stats_lines(const sdcard_stats_t *s)
{
    count_line("page reads", &s->read[1]);
    count_line("page writes", &s->write[1]);
    count_line("other reads", &s->read[0]);
    count_line("other writes", &s->write[0]);
    line("  errors of the bus at each speed, the fastest first: %lu %lu %lu %lu\r\n",
         (unsigned long)s->errors[0], (unsigned long)s->errors[1], (unsigned long)s->errors[2], (unsigned long)s->errors[3]);
}

static void add(sdcard_stats_t *sum, const sdcard_stats_t *s)
{
    uint32_t *const to = (uint32_t *)sum;
    const uint32_t *const from = (const uint32_t *)s;
    const uint32_t longest_read = sum->read[1].max_us, longest_write = sum->write[1].max_us;
    for (unsigned k = 0; k < sizeof(*s) / 4u; ++k) to[k] += from[k];
    sum->read[1].max_us = longest_read > s->read[1].max_us ? longest_read : s->read[1].max_us;
    sum->write[1].max_us = longest_write > s->write[1].max_us ? longest_write : s->write[1].max_us;
}

#define MODES  5u
#define ROUNDS 3u
#define STEPS  128u     /* 7 reads and a write: about what Doom286 does in 192 KB */

void sdcard_log_start(uint32_t lba, uint32_t sectors, uint8_t *space, unsigned cache_kb)
{
    static const char *const names[MODES] = { "as before", "with CRC", "High Speed", "High Speed", "High Speed" };
    sdcard_stats_t *const sum = (sdcard_stats_t *)(void *)(space + 1024);
    unsigned mhz[MODES] = { 0 };
    uint32_t r = time_us_32() | 1u;
    BYTE cid[16];

    _Static_assert(1024u + MODES * sizeof(sdcard_stats_t) <= 4096u, "");
    memset(sum, 0, MODES * sizeof(*sum));
    line("\r\n==== start: clk_sys %lu MHz, %u KiB of pages, page file at sector %lu",
         (unsigned long)(clock_get_hz(clk_sys) / 1000000u), cache_kb, (unsigned long)lba);
    if (disk_ioctl(0, MMC_GET_CID, cid) == RES_OK)
        line(", card %02X %.2s %.5s %u.%u of %u/%u", cid[0], (const char *)cid + 1, (const char *)cid + 3, cid[8] >> 4, cid[8] & 15u,
             cid[14] & 15u, 2000u + (cid[13] & 15u) * 16u + (cid[14] >> 4));
    line("\r\n");
    sdcard_paging = true;
    for (unsigned round = 0; round < ROUNDS; ++round)
        for (unsigned k = 0; k < MODES; ++k) {
            const unsigned mode = (k + 2u * round) % MODES;
            if (!(mhz[mode] = sdcard_test_mode(mode))) continue;
            memset(&sdcard_stats, 0, sizeof(sdcard_stats));
            for (unsigned step = 0; step < STEPS; ++step) {
                r ^= r << 13; r ^= r >> 17; r ^= r << 5;
                const uint32_t at = lba + r % (sectors / 2u) * 2u;
                if (step % 8u == 7u) disk_write(0, space, at, 2); else disk_read(0, space, at, 2);
            }
            disk_ioctl(0, CTRL_SYNC, NULL);
            add(&sum[mode], &sdcard_stats);
        }
    sdcard_paging = false;
    const unsigned now = sdcard_test_mode(MODES);
    for (unsigned mode = 0; mode < MODES; ++mode) {
        if (!mhz[mode]) continue;
        line("%s, %u MHz\r\n", names[mode], mhz[mode]);
        stats_lines(&sum[mode]);
        save();
    }
    line("the card goes on at %u MHz\r\n", now);
    save();
    sdcard_log_exec();
}

void sdcard_log_exec(void)
{
    memset(&sdcard_stats, 0, sizeof(sdcard_stats));
    started = time_us_32();
}

void sdcard_log_exit(const char *name, unsigned psp)
{
    const uint32_t ms = (time_us_32() - started) / 1000u;
    if (ms >= 3000u) {
        const sdcard_stats_t s = sdcard_stats;
        sdcard_measure();
        line("%s at %04X: %lu.%03lu s", name, psp, (unsigned long)(ms / 1000u), (unsigned long)(ms % 1000u));
        if (sdcard_speed.mhz) line(", the card at %u MHz, %u us a sector", sdcard_speed.mhz, sdcard_speed.us);
        line("\r\n");
        stats_lines(&s);
        save();
    }
    sdcard_log_exec();
}
#endif
