#pragma once
/* The audio tracks of a CD-ROM image: see cdaudio.c */
#include <stdbool.h>
#include <stdint.h>

#define CDAUDIO_MEMORY_SIZE (128u * 1024u)

/* At the start, if there is a CD-ROM drive and PSRAM. Without it every disc
 * has its one track of data, and nothing plays. */
void cdaudio_set_memory(void *memory);
bool cdaudio_present(void);

/* The disc of a slot changed: the path of its image, or NULL */
void cdaudio_insert(int slot, const char *image);

/* The tracks of the disc, or 0: no list of them */
unsigned cdaudio_tracks(int slot, unsigned *first);
uint32_t cdaudio_leadout(int slot);
/* The start of a track; its CONTROL/ADR byte: 41h data, 01h audio */
bool cdaudio_track(int slot, unsigned number, uint32_t *lba, uint8_t *control);

struct cdaudio_place {
    uint32_t lba, start;            /* there, and where its track starts */
    uint8_t track, index, control;
};
bool cdaudio_find(int slot, uint32_t lba, struct cdaudio_place *place);

bool cdaudio_play(int slot, uint32_t lba, uint32_t count);
void cdaudio_stop(void);            /* the first time it is a pause */
bool cdaudio_resume(int slot);
bool cdaudio_busy(int slot);
/* True: paused. `from`, `to`: what is to be played. */
bool cdaudio_status(int slot, uint32_t *from, uint32_t *to);
/* Which channel of the disc goes to left and right, and how loud, 0 to 255 */
void cdaudio_channels(const uint8_t input[2], const uint8_t volume[2]);
/* The CD volume in the mixer of the Sound Blaster, 0 to 31 */
void cdaudio_sb_volume(unsigned left, unsigned right);

extern volatile bool cdaudio_active;
/* On core 0, outside of FatFs, while cdaudio_active: some sectors of the card */
void cdaudio_service(void);
/* In the mixer, 44100 times a second, while cdaudio_active */
void cdaudio_mix(int *left, int *right);
