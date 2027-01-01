/*
 * frank-dev — file system helpers over DOS: paths, directory listings,
 * copying and deleting trees.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Adapted for absolute DOS paths. Names are the long ones, in UTF-8 as INT
 * 21h, AX=71xxh, gives them to FDC; on a drive without them (a CD) they are
 * those of DOS, in CP866 on INT 21h.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define FSX_PATH 384
#define FSX_DRIVES 26
#define AM_DIR 16
typedef int FRESULT;
enum { FR_OK=0, FR_NO_PATH=3, FR_DENIED=5, FR_MEMORY=8, FR_INVALID_NAME=123 };
bool fs_cwd(int drive, char *path);
bool fs_chdir(const char *path);
bool fsx_join(const char *base, const char *rel, char *out);
const char *fsx_name(const char *path);
bool fsx_is_dir(const char *path);
int fsx_attr(const char *path, int set);        /* set < 0: what it has, or -1 */
bool fsx_space(int drive, uint32_t *total_kb, uint32_t *free_kb);
bool fsx_label(int drive, char *name);          /* of the disk, 12 bytes */
int fsx_mkdir(const char *path);
/* What is there, by its short names and in CP866: for programs, and to start
 * one. What is not there as it is. */
bool fs_native(const char *path, char *out, size_t cap);
/* What is there by its long names: one file has one name then */
void fs_real(char path[FSX_PATH]);
static inline int fsx_drive(const char *path) { return path[0]-'A'; }
static inline bool fsx_is_root(const char *path) { return path[0] && !path[3]; }
const char *last_dot(const char *s);

/* A directory read whole: entries sorted, ".." first (but not at the root). */
typedef struct {
    const char *name;
    char alias[13];    /* the short name, in CP866 */
    uint16_t width;    /* the name's length in characters (cells) */
    uint32_t size;    /* bytes (files over 4 GB show as 4 GB) */
    uint16_t date, time;   /* FatFs's packed date and time */
    uint8_t attr;      /* AM_DIR, AM_RDO, AM_HID, AM_SYS, AM_ARC */
    uint8_t mark, was;  /* selected; before the last operation */
    uint8_t sized;      /* a directory with the size of its files */
} fsx_entry_t;

typedef enum { FSX_BY_NAME, FSX_BY_EXT, FSX_BY_TIME, FSX_BY_SIZE, FSX_UNSORTED } fsx_sort_t;

typedef struct fsx_names fsx_names_t;
typedef struct {
    fsx_entry_t *e;
    int n, cap;
    fsx_names_t *names;
} fsx_list_t;

/* A copy of s that lasts as long as *names, or NULL */
const char *fsx_keep(fsx_names_t **names, const char *s);
void fsx_forget(fsx_names_t **names);
fsx_entry_t *fsx_list_add(fsx_list_t *l, const char *name);     /* or NULL */

/* FR_OK, or the DOS error (the list is then empty) */
FRESULT fsx_list_read(fsx_list_t *l, const char *path, bool show_hidden);
void fsx_list_sort(fsx_list_t *l, fsx_sort_t by);
void fsx_list_free(fsx_list_t *l);

/* Copy (or move) a file or a whole directory into dst (the full target path).
 * The callback reports progress and asks about existing files; returns
 * FR_OK, FR_DENIED for "cancelled", or the DOS error. */
typedef struct {
    /* the file being copied, bytes done of it and its size; false: cancel */
    bool (*progress)(void *ctx, const char *src, uint64_t done, uint64_t size);
    /* dst exists: 0 overwrite, 1 overwrite all, 2 skip, 3 cancel */
    int (*exists)(void *ctx, const char *dst);
    void *ctx;
    bool overwrite_all, cancelled;
} fsx_op_t;
FRESULT fsx_copy(fsx_op_t *op, const char *src, const char *dst);
/* rename on one drive; copy and delete from one drive to another */
FRESULT fsx_move(fsx_op_t *op, const char *src, const char *dst);
/* delete a file or a directory with everything in it */
FRESULT fsx_delete(fsx_op_t *op, const char *path);
const char *fsx_error(FRESULT r);

bool fsx_exists(const char *path);
void fsx_parent(char *path);
int fs_temp(const char *near, char *out, const char *ext, int *fd);
int fs_publish(const char *tmp, const char *dest);
int fs_unlink(const char *path);
