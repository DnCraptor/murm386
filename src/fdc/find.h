/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "fs.h"

/* All the files under dir; false when Esc stopped it */
bool find_size(const char *dir, uint64_t *bytes);
/* Choose a directory of the drive that path is on; it is the new path */
bool find_tree(char *path);
/* Asks for a mask and a text, searches the drive of dir and shows what there
 * is. True: dir is the file or directory to go to. dir has FSX_PATH bytes. */
bool find_files(char *dir, char *mask, int mask_cap, char *what, int what_cap, void (*view)(const char *));

uint32_t fold(uint32_t cp);                     /* a small letter */
/* masks like "*.c *.h", * and ?, without a difference of large and small */
bool wild(const char *masks, const char *name);
