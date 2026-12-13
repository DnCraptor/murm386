/*
 * frank-dev — the IDE: editor windows on a desktop, in the manner of Turbo
 * Pascal 7, with the C compiler on the board behind Compile and Run.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

/* Open the IDE (with path in a window, if given; dir: where Open starts) and
 * stay in it until Alt+X. Modified buffers prompt on exit. */
void ide_edit(const char *path, const char *dir);
