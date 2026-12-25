/*
 * audio.h - the sound formats of WAV and AVI files and of waveOut's
 * programs, as PCM for the wave driver: PCM itself, Microsoft's and IMA's
 * ADPCM, GSM 6.10 (Windows' audio compression manager had them), A-law and
 * u-law. All but PCM become 16 bits.
 *
 * A sound is addressed by its PCM bytes; winn_audio_read() decodes the
 * blocks it is in, the last one kept.
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#ifndef WINN_AUDIO_H
#define WINN_AUDIO_H

#include <stdint.h>

typedef struct {
    uint16_t tag, channels;
    uint16_t bits;              /* of the PCM */
    uint16_t block;             /* bytes that are decoded together */
    uint32_t rate;
    uint32_t samples;           /* a block's, for each channel */
    uint32_t frame;             /* bytes of a PCM sample of all channels */
    int16_t coef[2 * 32];       /* Microsoft's ADPCM */
    /* what winn_audio_read() has of a block */
    uint8_t *work;              /* the block as it is, then its PCM */
    uint32_t have, valid;       /* the block's number (-1: none), its PCM bytes */
    void *gsm;
} winn_audio;

/* bytes of the sound's data, as it is in the file */
typedef int (*winn_audio_fetch)(void *context, uint32_t offset, void *to, unsigned n);

/* a WAVEFORMAT(EX) of n bytes: 1 if it can be played (nothing to free then
 * until winn_audio_read()) */
int winn_audio_format(winn_audio *a, const uint8_t *format, unsigned n);
/* the PCM bytes of so many bytes of data */
uint32_t winn_audio_size(const winn_audio *a, uint32_t bytes);
/* and the data's bytes for so many of PCM (whole blocks) */
uint32_t winn_audio_bytes(const winn_audio *a, uint32_t pcm);
/* n PCM bytes from offset (both whole samples), of data of bytes bytes */
int winn_audio_read(winn_audio *a, uint32_t bytes, uint32_t offset, void *to, unsigned n,
                    winn_audio_fetch fetch, void *context);
/* other data from here on, which goes on where the last block read ended
 * (waveOut's headers) */
void winn_audio_forget(winn_audio *a);
void winn_audio_free(winn_audio *a);

#endif
