/* DHRY16: Dhrystone 2.1 for 16-bit DOS (large model, as CheckIt's), timed
 * by the BIOS tick count. Three passes of at least PASS_TICKS ticks: a
 * warm-up, the measured pass, and a repeat. The measured pass is bracketed
 * by INT 2Fh AX=E308h (murm386 XLAT_LOG builds: the xlat.log window opens
 * and closes there; elsewhere the call is refused and changes nothing). */
#include <stdio.h>
#include <stdlib.h>
#include <dos.h>
#include "dhry.h"

Rec_Pointer Ptr_Glob, Next_Ptr_Glob;
int Int_Glob;
Boolean Bool_Glob;
char Ch_1_Glob, Ch_2_Glob;
int Arr_1_Glob[50];
int Arr_2_Glob[50][50];

#ifndef PASS_TICKS
#define PASS_TICKS 91u      /* 5 s of 18.2065 Hz */
#endif
#ifndef CHUNK
#define CHUNK 500u
#endif

static unsigned long ticks(void)
{
    volatile unsigned long far *t = (volatile unsigned long far *)MK_FP(0x40, 0x6c);
    unsigned long a, b;
    do { a = *t; b = *t; } while (a != b);
    return a;
}

/* 1 when an XLAT_LOG firmware took the request. */
static int mark(int open)
{
    union REGS r;
    r.x.ax = 0xE308;
    r.x.bx = open ? 1 : 0;
    int86(0x2f, &r, &r);
    return !r.x.cflag && r.x.ax == 0 && r.x.bx == 0x4C47;     /* 'LG' */
}

int main(void)
{
    One_Fifty Int_1_Loc, Int_2_Loc, Int_3_Loc;
    char Ch_Index;
    Enumeration Enum_Loc;
    Str_30 Str_1_Loc, Str_2_Loc;
    unsigned Run_Index = 0, i;
    int pass, logged = 0;
    unsigned long runs[3], dt[3], t0, t;

    Next_Ptr_Glob = (Rec_Pointer)malloc(sizeof(Rec_Type));
    Ptr_Glob = (Rec_Pointer)malloc(sizeof(Rec_Type));
    if (!Next_Ptr_Glob || !Ptr_Glob)
        return 1;
    Ptr_Glob->Ptr_Comp = Next_Ptr_Glob;
    Ptr_Glob->Discr = Ident_1;
    Ptr_Glob->variant.var_1.Enum_Comp = Ident_3;
    Ptr_Glob->variant.var_1.Int_Comp = 40;
    strcpy(Ptr_Glob->variant.var_1.Str_Comp, "DHRYSTONE PROGRAM, SOME STRING");
    strcpy(Str_1_Loc, "DHRYSTONE PROGRAM, 1'ST STRING");
    Arr_2_Glob[8][7] = 10;
    Int_1_Loc = Int_2_Loc = Int_3_Loc = 0;
    Enum_Loc = Ident_1;

    printf("DHRY16 1.0: Dhrystone 2.1, 16-bit large model, 3 passes of 5 s\n");
    for (pass = 0; pass < 3; ++pass) {
        if (pass == 1)
            logged = mark(1);
        runs[pass] = 0;
        t = ticks();
        do t0 = ticks(); while (t0 == t);          /* start at a tick edge */
        do {
            for (i = 0; i < CHUNK; ++i) {
                ++Run_Index;
                Proc_5();
                Proc_4();
                Int_1_Loc = 2;
                Int_2_Loc = 3;
                strcpy(Str_2_Loc, "DHRYSTONE PROGRAM, 2'ND STRING");
                Enum_Loc = Ident_2;
                Bool_Glob = !Func_2(Str_1_Loc, Str_2_Loc);
                while (Int_1_Loc < Int_2_Loc) {
                    Int_3_Loc = 5 * Int_1_Loc - Int_2_Loc;
                    Proc_7(Int_1_Loc, Int_2_Loc, &Int_3_Loc);
                    Int_1_Loc += 1;
                }
                Proc_8(Arr_1_Glob, Arr_2_Glob, Int_1_Loc, Int_3_Loc);
                Proc_1(Ptr_Glob);
                for (Ch_Index = 'A'; Ch_Index <= Ch_2_Glob; ++Ch_Index) {
                    if (Enum_Loc == Func_1(Ch_Index, 'C')) {
                        Proc_6(Ident_1, &Enum_Loc);
                        strcpy(Str_2_Loc, "DHRYSTONE PROGRAM, 3'RD STRING");
                        Int_2_Loc = (int)Run_Index;
                        Int_Glob = (int)Run_Index;
                    }
                }
                Int_2_Loc = Int_2_Loc * Int_1_Loc;
                Int_1_Loc = Int_2_Loc / Int_3_Loc;
                Int_2_Loc = 7 * (Int_2_Loc - Int_3_Loc) - Int_1_Loc;
                Proc_2(&Int_1_Loc);
            }
            runs[pass] += CHUNK;
            dt[pass] = ticks() - t0;
        } while (dt[pass] < PASS_TICKS);
        if (pass == 1 && logged)
            mark(0);
    }

    /* The end state Weicker's dhry_1.c prints for checking. */
    if (Int_Glob != 5 || Bool_Glob != 1 || Ch_1_Glob != 'A' || Ch_2_Glob != 'B' ||
        Arr_1_Glob[8] != 7 || Int_1_Loc != 5 || Int_2_Loc != 13 || Int_3_Loc != 7 ||
        Enum_Loc != Ident_2 || Ptr_Glob->variant.var_1.Int_Comp != 17 ||
        Next_Ptr_Glob->variant.var_1.Int_Comp != 18 ||
        strcmp(Ptr_Glob->variant.var_1.Str_Comp, "DHRYSTONE PROGRAM, SOME STRING") ||
        strcmp(Str_2_Loc, "DHRYSTONE PROGRAM, 2'ND STRING")) {
        printf("FAIL: wrong end state\n");
        return 2;
    }
    for (pass = 0; pass < 3; ++pass) {
        const double dps = (double)runs[pass] * 18.2065 / (double)dt[pass];
        printf("pass %d%s: %lu runs in %lu ticks: %.0f Dhrystones/s, %.2f DMIPS\n",
               pass + 1, pass == 0 ? " (warm-up)" : pass == 1 ? (logged ? " (logged)" : "") : "",
               runs[pass], dt[pass], dps, dps / 1757.0);
    }
    return 0;
}
