/* Where the time of the SD card goes: <SD_DATA_DIR>/sdcard.log (firmware built
 * with cmake -DSDCARD_STATS=ON). */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* The page file is there and nothing in it is needed yet: reads and writes in
 * it at each speed of the card. space: 4 KiB. */
void sdcard_log_start(uint32_t lba, uint32_t sectors, uint8_t *space, unsigned cache_kb);
void sdcard_log_exec(void);             /* a program starts */
void sdcard_log_exit(const char *name, unsigned psp);  /* and ended: what it had of the card, if it ran for 3 seconds */

#ifdef __cplusplus
}
#endif
