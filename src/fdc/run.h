/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>

enum build_mode { RUN, COMPILE, MAKE };
void dev_init(void);
const char *dev_dir(void);      /* C:\FDC */
void dev_view(const char *path);
bool dev_file(const char *path);
/* A line that is for FDC itself: no, done, or its program starts when FDC has
 * left. dev_back() is for the time after that. */
enum { NOT_MINE, DONE, LEAVES };
int dev_dispatch(const char *native, const char *dir);
typedef struct {
    bool wait;                  /* for a key */
    uint32_t start;
    char cwd[384], tmp[384];    /* to go back to; to be deleted */
} dev_back_t;
dev_back_t *dev_state(void);
bool dev_back(void);             /* it told how the program ended */
int dev_build(const char *path, enum build_mode mode, const char *args,
              char *messages, size_t cap);
void dev_wait(int code, unsigned elapsed);
