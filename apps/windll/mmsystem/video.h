/*
 * video.h - the pictures of AVI files as 8-bit DIBs: uncompressed ones
 * (8, 16, 24, 32 bits), Microsoft's RLE8 and Video 1 (CRAM, 8 and 16
 * bits) and Cinepak. A movie of 8 bits keeps its own palette; of more, it
 * is dithered into a 6x6x6 cube of colours.
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#ifndef WINN_VIDEO_H
#define WINN_VIDEO_H

#include <stdint.h>

#define WINN_VIDEO_STRIPS 32u

typedef struct {
    int width, height, bits, codec;
    int down;                   /* an uncompressed one's rows from the top */
    int pitch;
    uint8_t *pixels;            /* the picture, bottom up */
    uint16_t *wide;             /* Video 1's own of 16 bits */
    void *books[WINN_VIDEO_STRIPS]; /* Cinepak's codebooks, of each strip */
} winn_video;

/* a BITMAPINFOHEADER's (its height negative: rows from the top): 1 if its
 * frames can be decoded (none otherwise) */
int winn_video_format(winn_video *v, uint32_t compression, int width, int height, int bits);
int winn_video_start(winn_video *v);        /* the picture, black: 0 no memory */
void winn_video_frame(winn_video *v, const uint8_t *data, uint32_t n);
void winn_video_shown(winn_video *v);       /* after the frames: pixels is the last one's */
void winn_video_colour(unsigned index, uint8_t rgb[3]);    /* the cube's, 0..215 */
void winn_video_free(winn_video *v);

#endif
