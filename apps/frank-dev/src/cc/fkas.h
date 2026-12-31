/*
 * frank-dev — fkas, the Thumb-1 assembler for gcc 2.95.3's output (see fkas.c).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

/* src (NUL-terminated assembly) to an ELF32 relocatable object in *obj (malloc'd,
 * *objlen bytes); 0, or -1 with the messages in *errors (malloc'd, or NULL) */
int fkas_assemble(const char *src, const char *name, uint8_t **obj, uint32_t *objlen, char **errors);
