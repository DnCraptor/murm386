/* SPDX-License-Identifier: GPL-3.0-or-later
 * What FDC has of the C library and of DOS inside the firmware. Its memory is
 * from the pool of XMS, its own variables are there too (FDC_STATE), and its
 * code runs on a stack there; DOS is called on the stack of the shell, so a
 * program has the same place as one from the prompt. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "fdc.h"

/* ---- variables: a block for each file that has some, all of them zero at
 * the start. FDC can run in a shell that FDC started: each has its own. */
enum { FDC_CMDR, FDC_IDE, FDC_LANG, FDC_RT, FDC_RUN, FDC_SCREEN, FDC_VIEW, FDC_BLOCKS };
extern void *fdc_block[FDC_BLOCKS];
#define FDC_STATE(type, block) \
    _Static_assert(__alignof__(type) <= 8, "alignment"); \
    const unsigned block##_size = sizeof(type)
extern const unsigned FDC_CMDR_size, FDC_IDE_size, FDC_LANG_size, FDC_RUN_size,
                      FDC_SCREEN_size, FDC_VIEW_size;
int fdc_main(void);

/* ---- memory */
void *fdc_realloc(void *p, size_t size);
void *fdc_calloc(size_t count, size_t size);
uint32_t fdc_memory(void);                      /* the largest free block of XMS */
#define malloc(size)        fdc_realloc(NULL, size)
#define calloc(count, size) fdc_calloc(count, size)
#define realloc(p, size)    fdc_realloc(p, size)
#define free(p)             ((void)fdc_realloc(p, 0))

/* ---- interrupts */
typedef struct fdc_regs regs_t;
void fdc_int(int number, regs_t *r);
static inline uint8_t hi(uint16_t v) { return v >> 8; }
static inline uint8_t lo(uint16_t v) { return (uint8_t)v; }

/* Memory of DOS for the calls that get an address. dos_call() makes INT 21h
 * with DS = ES = low_seg(): *low goes there and comes back. 0 or the error. */
typedef struct {
    uint8_t params[22];
    char path[128], other[128];
    uint8_t dta[64], tail[128];
    uint8_t fcb[2][37];
} low_t;
low_t *low_block(void);
uint16_t low_seg(void);
#define LOW(field) offsetof(low_t, field)
int dos_call(regs_t *r);

uint8_t phys_read8(uint32_t linear);
uint16_t phys_read16(uint32_t linear);
void phys_write16(uint32_t linear, uint16_t value);
void phys_write(uint32_t linear, const void *data, size_t size);
void phys_read(uint32_t linear, void *data, size_t size);
void fdc_long_names(bool on);   /* AX=71xxh takes and gives UTF-8: only around a call */
uint16_t dos_alloc_low(uint32_t bytes);         /* a segment, or 0 */
void dos_free_low(uint16_t seg);
uint32_t dos_yield(void);       /* the devices run; microseconds */

/* ---- files of DOS, and text to its output. Names are in UTF-8 (fs.c) */
int fdc_open(const char *name);                 /* to read it */
int fdc_create(const char *name);
int fdc_read(int handle, void *data, int size);
int fdc_write(int handle, const void *data, int size);
int fdc_close(int handle);
int32_t fdc_seek(int handle, int32_t offset, int origin);
int32_t fdc_length(int handle);
bool fdc_file(const char *name);                /* is there one */
void fdc_printf(const char *format, ...) __attribute__((format(printf, 1, 2)));
void fdc_puts(const char *s);

/* ---- other programs */
#define PROGRAM_PATH 128
int dos_getenv_copy(const char *name, char *out, size_t cap);   /* 0: there is one */
int dos_find_program(const char *name, char out[PROGRAM_PATH]); /* 0: found */
typedef struct { uint16_t error; uint8_t type, code; } spawn_t;
/* args without argv[0]. 0: it ran. -1: an error of DOS, or 0 for bad arguments */
int dos_spawn(const char *path, const char *const args[], uint16_t env, spawn_t *result);

/* ---- a program without FDC in memory: fdc_main() returns after fdc_leave()
 * (no dos_call() between them: they use the same memory),
 * all of FDC's XMS is free while the program runs, and fdc_main() starts anew.
 * What it has to know then is in a block of DOS memory. */
bool fdc_leave(const char *path, const char *const args[], uint16_t env);  /* env is freed after it */
bool fdc_leave_shell(const char *line);         /* COMMAND /C, a line in CP866 */
bool fdc_keep(const void *data, size_t size);
size_t fdc_kept(void *data, size_t size);       /* 0: FDC starts for the first time */
const spawn_t *fdc_result(void);                /* of that program */
uint32_t fdc_memory_without(void);              /* the largest free block when FDC has left */
