/* included before every cc1 file: what frank-dev's C library lacks */
#pragma once
#ifndef __ASSEMBLER__
#define alloca __builtin_alloca
#define LOCALEDIR "/"
#define TARGET_NAME "thumb-coff"
static int getpid(void) { return 1; }
#endif
#ifndef __ASSEMBLER__
/* toplev.c's run time (-ftime-report): not measured */
struct rusage { struct { long tv_sec, tv_usec; } ru_utime, ru_stime; };
static int getrusage(int who, struct rusage *r) { (void)who; r->ru_utime.tv_sec = r->ru_utime.tv_usec = 0;
    r->ru_stime.tv_sec = r->ru_stime.tv_usec = 0; return 0; }
#endif
