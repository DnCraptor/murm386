/*
 * frank-dev — miniJVM's memory (jvm_malloc & co, utils/d_type.h): Doug Lea's
 * malloc (frank-sdk/platform/dlmalloc.c, public domain) as one mspace in a
 * block of the run's heap. The JVM makes many thousands of small blocks
 * (strings, fields, hash entries); each from the run's heap costs 32 bytes
 * more (its record and PSRAM malloc's), which took 8 MB to start Hello.
 * Here a block costs 8. The block is taken at the start, as big as there is
 * less some for the firmware's calls (files, the network) and given back
 * when the run ends, as any of a program's memory is.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define ONLY_MSPACES 1
#define HAVE_MMAP 0
#define HAVE_MORECORE 0
#define NO_MALLOC_STATS 1
#define USE_LOCKS 0
#define ABORT_ON_ASSERT_FAILURE 0
#define MALLOC_FAILURE_ACTION
#define LACKS_SYS_MMAN_H 1
#define LACKS_UNISTD_H 1
#define LACKS_SYS_PARAM_H 1
#define LACKS_SCHED_H 1
#define LACKS_TIME_H 1
#include <stdio.h>
#include "../../frank-sdk/platform/dlmalloc.c"

#define RESERVE (256u * 1024u)   /* left to the firmware's own calls */

static mspace arena;
static size_t arena_size;
static size_t used, peak;
int frank_jvm_plain;             /* the run's own malloc, no arena (java.trace "3") */

static int arena_init(void) {
    if (arena) return 1;
    /* the biggest block there is, then that less the reserve */
    size_t lo = 256u * 1024u, hi = 16u << 20;
    while (hi - lo > 64u * 1024u) {
        const size_t mid = (lo + hi) / 2;
        void *p = malloc(mid);
        if (p) free(p), lo = mid;
        else hi = mid;
    }
    arena_size = lo > RESERVE + 512u * 1024u ? lo - RESERVE : lo / 2;
    void *base = malloc(arena_size);
    if (!base) return 0;
    arena = create_mspace_with_base(base, arena_size, 0);
    return arena != 0;
}

size_t frank_jvm_heap_size(void) { return arena_init() ? arena_size : 0; }

void *frank_jvm_malloc(size_t n) {
    if (frank_jvm_plain) return malloc(n);
    void *p = arena_init() ? mspace_malloc(arena, n) : NULL;
    if (p && (used += mspace_usable_size(p)) > peak) peak = used;
    if (!p && n) {
        /* miniJVM takes NULL for granted in most places (a class's parts):
         * the run ends here, rather than on a NULL a little later */
        fflush(stdout);
        fprintf(stderr, "\njava: out of memory (the JVM has %u KB)\n", (unsigned)(arena_size / 1024));
        exit(3);
    }
    return p;
}

void *frank_jvm_calloc(size_t n) {
    void *p = frank_jvm_malloc(n);
    if (p) memset(p, 0, n);
    return p;
}

void frank_jvm_free(void *p) {
    if (!p) return;
    if (frank_jvm_plain) {
        free(p);
        return;
    }
    used -= mspace_usable_size(p);
    mspace_free(arena, p);
}

void *frank_jvm_realloc(void *p, size_t n) {
    if (frank_jvm_plain) return realloc(p, n);
    if (!p) return frank_jvm_malloc(n);
    const size_t was = mspace_usable_size(p);
    void *q = mspace_realloc(arena, p, n);
    if (!q && n) {
        fflush(stdout);
        fprintf(stderr, "\njava: out of memory (the JVM has %u KB)\n", (unsigned)(arena_size / 1024));
        exit(3);
    }
    if (q && (used += mspace_usable_size(q) - was) > peak) peak = used;
    return q;
}

/* (java.trace) how full it got */
void frank_jvm_heap_report(void) {
    if (arena) fprintf(stderr, "[java heap: %u KB at most of %u KB]\n", (unsigned)(peak / 1024), (unsigned)(arena_size / 1024));
}
