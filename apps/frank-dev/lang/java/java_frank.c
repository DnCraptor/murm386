/*
 * frank-dev — Java: miniJVM (digitalgust's, third_party/minijvm, MIT; its class
 * library GPL-2.0 with the Classpath exception) as a program on the card:
 *
 *   java.elf Hello.class [args]     the class's main (the classpath its directory)
 *   java.elf app.jar Main [args]    a jar and its main class
 *
 * Classes are compiled on a PC (javac --release 8, against minijvm_rt.jar:
 * examples/java/build.sh). The class library is /frankdev/lang/java/
 * minijvm_rt.jar; the heap is malloc's (PSRAM), collected by miniJVM's
 * collector thread, which runs as the board's cooperative threads do.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Altered for murm386: a DOS path for the class or jar (see main).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fk.h>

#define RT "/frankdev/lang/java/minijvm_rt.jar"

int minijvm_main(int argc, char **argv);

unsigned frank_jvm_tick;
unsigned frank_zip_reads, frank_zip_bytes, frank_zip_us;   /* (java.trace) the jar's reads */

/* from the interpreter's backward branches: the board's keys, console and
 * watchdog, and the other threads' turn (the collector's) */
void frank_jvm_poll(void) {
    static unsigned long long next;
    const unsigned long long now = fk_time_us();
    if (now < next) return;
    next = now + 5000;
    fk_yield();
}

extern int frank_jvm_trace;

static char dir[256];   /* the class's (or jar's) directory: the sources are there */

/* an exception nobody caught, at a line of the program's own class cls
 * (a/b/C$D): the IDE goes to a/b/C.java there */
void frank_jvm_error(const char *cls, int line, const char *what) {
    static int told;
    if (told++) return;
    char path[400];
    const size_t n = strcspn(cls, "$");
    snprintf(path, sizeof path, "%s%.*s.java", dir, (int) n, cls);
    char msg[200];
    const char *w = what;
    if (!strncmp(w, "java/lang/", 10)) w += 10;   /* (ArithmeticException: / by zero) */
    snprintf(msg, sizeof msg, "%s", w);
    for (size_t k = strlen(msg); k && (msg[k - 1] == ' ' || msg[k - 1] == ':'); k--) msg[k - 1] = 0;
    for (char *p = msg; *p && *p != ':'; p++)   /* the class's name: dots */
        if (*p == '/') *p = '.';
    fk_error_at(path, line, msg);
}

int main(int argc, char **argv) {
    {   /* /frankdev/tmp/java.trace there: the threads' waits on the console */
        FILE *t = fopen("/frankdev/tmp/java.trace", "rb");
        if (t) {
            extern int frank_jvm_plain;
            const int c = fgetc(t);
            frank_jvm_trace = c == '2' ? 2 : 1, frank_jvm_plain = c == '3';
            fclose(t);
        }
        if (frank_jvm_trace && (t = fopen("/frankdev/tmp/heap.log", "w"))) fprintf(t, "[main at %p]\n", (void *)main), fclose(t);
    }
    if (argc < 2) {
        printf("java CLASS.class [args] | java CLASS.java (its .class) | java APP.jar MAINCLASS [args]: classes built on a PC (javac --release 8)\n");
        return 1;
    }
    static char cls[128], cp[300];
    /* murm386: the path may be DOS's, C:\DIR\NAME.CLASS. The classpath has
       ':' between its parts and '/' in them, so: no drive (the current one
       is meant), '/' for '\\', and the extension in small letters. */
    static char unix_path[300];
    {
        const char *from = argv[1];
        if (from[0] && from[1] == ':') from += 2;
        size_t n = 0;
        for (; from[n] && n + 1 < sizeof unix_path; n++) unix_path[n] = from[n] == '\\' ? '/' : from[n];
        unix_path[n] = 0;
        char *ext = strrchr(unix_path, '.');
        if (ext && !strchr(ext, '/'))
            for (char *c = ext; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 'a' - 'A';
    }
    const char *path = unix_path;
    const char *slash = strrchr(path, '/');
    const size_t dl = slash ? (size_t)(slash - path + 1) : 0;
    memcpy(dir, path, dl);
    dir[dl] = 0;
    char *v[40];
    int n = 0, first = 2;
    v[n++] = "java";
    v[n++] = "-Xgcmalloc";
    v[n++] = "-Xmx4M";
    v[n++] = "-bootclasspath";
    v[n++] = RT;
    const char *dot = strrchr(path, '.');
    if (dot && !strcmp(dot, ".jar")) {
        if (argc < 3) {
            printf("java %s MAINCLASS: which class has main\n", path);
            return 1;
        }
        snprintf(cp, sizeof cp, "%s:%s", path, dl ? dir : "./");   /* (PATHSEPARATOR: POSIX's) */
        snprintf(cls, sizeof cls, "%s", argv[2]);
        first = 3;
    } else {
        snprintf(cp, sizeof cp, "%s", dl ? dir : "./");
        snprintf(cls, sizeof cls, "%s", slash ? slash + 1 : path);
        char *d = strrchr(cls, '.');
        if (d && !strcmp(d, ".java")) {
            /* the source: its class, compiled on a PC beside it */
            char cf[400];
            snprintf(cf, sizeof cf, "%.*s.class", (int) (dot - path), path);
            FILE *t = fopen(cf, "rb");
            if (!t) {
                printf("java: %s is not compiled: javac --release 8 on a PC (examples/java/build.sh), then the .class here\n", path);
                fk_error_at(path, 0, "not compiled: javac on a PC, the .class beside it");
                return 1;
            }
            fclose(t);
        }
        if (d && (!strcmp(d, ".class") || !strcmp(d, ".java"))) *d = 0;
    }
    v[n++] = "-cp";
    v[n++] = cp;
    v[n++] = cls;
    for (int i = first; i < argc && n < 39; i++) v[n++] = argv[i];
    v[n] = NULL;
    const int r = minijvm_main(n, v);
    if (frank_jvm_trace) {
        extern void frank_jvm_heap_report(void);
        frank_jvm_heap_report();
        fprintf(stderr, "[jar: %u reads, %u KB, %u ms]\n", frank_zip_reads, frank_zip_bytes / 1024, frank_zip_us / 1000);
        extern unsigned frank_stat_calls, frank_stat_us;
        fprintf(stderr, "[stat: %u, %u ms]\n", frank_stat_calls, frank_stat_us / 1000);
    }
    return r;
}

