#ifndef MURM386_FRANK_GCC295_VIA_H
#define MURM386_FRANK_GCC295_VIA_H

/* A legacy indirect call is BL _call_via_rN followed here by BX rN.
 * The target sees all original argument registers, flags, stack and LR.
 * In particular, do not use an ordinary C wrapper or BLX rN here. The
 * existing Frank ELF/EZ import veneers also preserve every register. */
#define FK_G295_VIA(name, reg) \
static void __attribute__((naked, noinline, used)) fk_g295_via_##name(void) \
{ __asm volatile("bx " #reg); }
FK_G295_VIA(r0, r0)
FK_G295_VIA(r1, r1)
FK_G295_VIA(r2, r2)
FK_G295_VIA(r3, r3)
FK_G295_VIA(r4, r4)
FK_G295_VIA(r5, r5)
FK_G295_VIA(r6, r6)
FK_G295_VIA(r7, r7)
FK_G295_VIA(r8, r8)
FK_G295_VIA(r9, r9)
FK_G295_VIA(sl, r10)
FK_G295_VIA(fp, r11)
FK_G295_VIA(ip, r12)
#undef FK_G295_VIA

#define FRANK_GCC295_VIA_EXPORTS(X) \
    X("_call_via_r0", fk_g295_via_r0), X("_call_via_r1", fk_g295_via_r1), \
    X("_call_via_r2", fk_g295_via_r2), X("_call_via_r3", fk_g295_via_r3), \
    X("_call_via_r4", fk_g295_via_r4), X("_call_via_r5", fk_g295_via_r5), \
    X("_call_via_r6", fk_g295_via_r6), X("_call_via_r7", fk_g295_via_r7), \
    X("_call_via_r8", fk_g295_via_r8), X("_call_via_r9", fk_g295_via_r9), \
    X("_call_via_sl", fk_g295_via_sl), X("_call_via_fp", fk_g295_via_fp), \
    X("_call_via_ip", fk_g295_via_ip)

#endif
