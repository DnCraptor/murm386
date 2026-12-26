/*
 * vfw.h - Video for Windows' codecs, installed in Windows (Indeo's
 * IR32.DLL and the like, Win16 drivers), for the movies video.h cannot
 * decode: each in a guest of its own, on the emulated 386 (ddi/windll.h's
 * driver_open).
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#ifndef WINN_VFW_H
#define WINN_VFW_H

#include <stdint.h>

typedef struct {
    void *driver;
    int bits;                   /* the picture's: 16 (5:5:5), 24, 32, or 8 with colors */
    const uint8_t *colors;      /* 256 RGBQUADs */
    uint8_t *in;                /* where a frame's chunk goes, before winn_vfw_frame */
    const uint8_t *out;         /* its picture, a DIB's, bottom up */
    uint32_t out_size;
    /* the driver's: the formats of the two, ICM_DECOMPRESS' parameters */
    uint8_t *in_format, *out_format, *params;
    uint32_t in_format_at, out_format_at, params_at;
} winn_vfw;

/* The codec of a stream (strh's fccHandler, or the format's biCompression):
 * the one SYSTEM.INI names, as VIDC.IV31=IR32.DLL, or else the file it is
 * known by, in the system directory. format: strf's bytes, the header and
 * what follows; largest: the largest chunk's size. 1 if it can decode the
 * movie. */
int winn_vfw_open(winn_vfw *v, uint32_t handler, const uint8_t *format, uint32_t format_size,
                  uint32_t largest);
/* the chunk of size bytes in v->in; shown 0: a frame passed over, only for
 * those after it. 0 if the codec is no more */
int winn_vfw_frame(winn_vfw *v, uint32_t size, int key, int shown);
void winn_vfw_close(winn_vfw *v);

#endif
