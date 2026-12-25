/* Dhrystone 2.1 (R. Weicker), as short as it gets, for the stand
 * (run_dos.sh): DHRY N does N runs, the harness takes the time.
 *   wcl -ms -0 -ox dhry.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { Ident_1, Ident_2, Ident_3, Ident_4, Ident_5 } Enumeration;
typedef int One_Fifty;
typedef char Capital_Letter;
typedef char Str_30[31];
typedef int Arr_1_Dim[50];
typedef int Arr_2_Dim[50][50];
typedef struct record {
    struct record *Ptr_Comp;
    Enumeration Discr;
    Enumeration Enum_Comp;
    int Int_Comp;
    char Str_Comp[31];
} Rec_Type, *Rec_Pointer;

Rec_Pointer Ptr_Glob, Next_Ptr_Glob;
int Int_Glob, Bool_Glob;
char Ch_1_Glob, Ch_2_Glob;
int Arr_1_Glob[50];
int Arr_2_Glob[50][50];

Enumeration Func_1(Capital_Letter Ch_1_Par_Val, Capital_Letter Ch_2_Par_Val)
{
    Capital_Letter Ch_1_Loc = Ch_1_Par_Val, Ch_2_Loc = Ch_1_Loc;
    if (Ch_2_Loc != Ch_2_Par_Val) return Ident_1;
    Ch_1_Glob = Ch_1_Loc;
    return Ident_2;
}
int Func_2(Str_30 Str_1_Par_Ref, Str_30 Str_2_Par_Ref)
{
    One_Fifty Int_Loc = 2;
    Capital_Letter Ch_Loc = 'A';
    while (Int_Loc <= 2)
        if (Func_1(Str_1_Par_Ref[Int_Loc], Str_2_Par_Ref[Int_Loc + 1]) == Ident_1) { Ch_Loc = 'A'; Int_Loc += 1; }
    if (Ch_Loc >= 'W' && Ch_Loc < 'Z') Int_Loc = 7;
    if (Ch_Loc == 'R') return 1;
    if (strcmp(Str_1_Par_Ref, Str_2_Par_Ref) > 0) { Int_Loc += 7; Int_Glob = Int_Loc; return 1; }
    return 0;
}
int Func_3(Enumeration Enum_Par_Val) { Enumeration Enum_Loc = Enum_Par_Val; return Enum_Loc == Ident_3; }
void Proc_7(One_Fifty a, One_Fifty b, One_Fifty *r) { One_Fifty Int_Loc = a + 2; *r = b + Int_Loc; }
void Proc_8(Arr_1_Dim A1, Arr_2_Dim A2, int v1, int v2)
{
    One_Fifty Int_Index, Int_Loc = v1 + 5;
    A1[Int_Loc] = v2;
    A1[Int_Loc + 1] = A1[Int_Loc];
    A1[Int_Loc + 30] = Int_Loc;
    for (Int_Index = Int_Loc; Int_Index <= Int_Loc + 1; ++Int_Index) A2[Int_Loc][Int_Index] = Int_Loc;
    A2[Int_Loc][Int_Loc - 1] += 1;
    A2[Int_Loc + 20][Int_Loc] = A1[Int_Loc];
    Int_Glob = 5;
}
void Proc_6(Enumeration v, Enumeration *r)
{
    *r = v;
    if (!Func_3(v)) *r = Ident_4;
    switch (v) {
    case Ident_1: *r = Ident_1; break;
    case Ident_2: *r = Int_Glob > 100 ? Ident_1 : Ident_4; break;
    case Ident_3: *r = Ident_2; break;
    case Ident_4: break;
    case Ident_5: *r = Ident_3; break;
    }
}
void Proc_3(Rec_Pointer *r) { if (Ptr_Glob) *r = Ptr_Glob->Ptr_Comp; Proc_7(10, Int_Glob, &Ptr_Glob->Int_Comp); }
void Proc_1(Rec_Pointer p)
{
    Rec_Pointer n = p->Ptr_Comp;
    *p->Ptr_Comp = *Ptr_Glob;
    p->Int_Comp = 5;
    n->Int_Comp = p->Int_Comp;
    n->Ptr_Comp = p->Ptr_Comp;
    Proc_3(&n->Ptr_Comp);
    if (n->Discr == Ident_1) {
        n->Int_Comp = 6;
        Proc_6(p->Enum_Comp, &n->Enum_Comp);
        n->Ptr_Comp = Ptr_Glob->Ptr_Comp;
        Proc_7(n->Int_Comp, 10, &n->Int_Comp);
    } else *p = *p->Ptr_Comp;
}
void Proc_2(One_Fifty *r)
{
    One_Fifty Int_Loc = *r + 10;
    Enumeration Enum_Loc;
    do if (Ch_1_Glob == 'A') { Int_Loc -= 1; *r = Int_Loc - Int_Glob; Enum_Loc = Ident_1; } while (Enum_Loc != Ident_1);
}
void Proc_4(void) { int b = Ch_1_Glob == 'A'; Bool_Glob = b | Bool_Glob; Ch_2_Glob = 'B'; }
void Proc_5(void) { Ch_1_Glob = 'A'; Bool_Glob = 0; }

int main(int argc, char **argv)
{
    One_Fifty Int_1_Loc, Int_2_Loc, Int_3_Loc;
    char Ch_Index;
    Enumeration Enum_Loc;
    static Str_30 Str_1_Loc, Str_2_Loc;
    static Rec_Type a, b;
    long Run_Index, Number_Of_Runs = argc > 1 ? atol(argv[1]) : 1000;
    Next_Ptr_Glob = &a; Ptr_Glob = &b;
    Ptr_Glob->Ptr_Comp = Next_Ptr_Glob;
    Ptr_Glob->Discr = Ident_1; Ptr_Glob->Enum_Comp = Ident_3; Ptr_Glob->Int_Comp = 40;
    strcpy(Ptr_Glob->Str_Comp, "DHRYSTONE PROGRAM, SOME STRING");
    strcpy(Str_1_Loc, "DHRYSTONE PROGRAM, 1'ST STRING");
    Arr_2_Glob[8][7] = 10;
    for (Run_Index = 1; Run_Index <= Number_Of_Runs; ++Run_Index) {
        Proc_5(); Proc_4();
        Int_1_Loc = 2; Int_2_Loc = 3;
        strcpy(Str_2_Loc, "DHRYSTONE PROGRAM, 2'ND STRING");
        Enum_Loc = Ident_2;
        Bool_Glob = !Func_2(Str_1_Loc, Str_2_Loc);
        while (Int_1_Loc < Int_2_Loc) { Int_3_Loc = 5 * Int_1_Loc - Int_2_Loc; Proc_7(Int_1_Loc, Int_2_Loc, &Int_3_Loc); Int_1_Loc += 1; }
        Proc_8(Arr_1_Glob, Arr_2_Glob, Int_1_Loc, Int_3_Loc);
        Proc_1(Ptr_Glob);
        for (Ch_Index = 'A'; Ch_Index <= Ch_2_Glob; ++Ch_Index)
            if (Enum_Loc == Func_1(Ch_Index, 'C')) {
                Proc_6(Ident_1, &Enum_Loc);
                strcpy(Str_2_Loc, "DHRYSTONE PROGRAM, 3'RD STRING");
                Int_2_Loc = (int)Run_Index; Int_Glob = (int)Run_Index;
            }
        Int_2_Loc = Int_2_Loc * Int_1_Loc;
        Int_1_Loc = Int_2_Loc / Int_3_Loc;
        Int_2_Loc = 7 * (Int_2_Loc - Int_3_Loc) - Int_1_Loc;
        Proc_2(&Int_1_Loc);
    }
    printf("%d %d %c %c %d %d %d %d %d %d %d %s %s\n", Int_Glob, Bool_Glob, Ch_1_Glob, Ch_2_Glob, Arr_1_Glob[8],
           Arr_2_Glob[8][7], Ptr_Glob->Int_Comp, Next_Ptr_Glob->Int_Comp, Int_1_Loc, Int_2_Loc, Int_3_Loc, Str_1_Loc, Str_2_Loc);
    return 0;
}
