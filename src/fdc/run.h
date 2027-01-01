/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>

enum build_mode { RUN, COMPILE, MAKE };
void dev_init(void);
const char *dev_dir(void);      /* C:\FDC */
void dev_view(const char *path);
bool dev_file(const char *path);
bool dev_dispatch(const char *native, const char *dir);
int dev_build(const char *path, enum build_mode mode, const char *args,
              char *messages, size_t cap);
void dev_wait(int code, unsigned elapsed);
