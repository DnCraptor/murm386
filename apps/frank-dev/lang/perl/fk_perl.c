/*
 * frank-dev — the board's API for Perl: FK::Gfx::line(0, 0, 319, 239, 15),
 * FK::Text::puts(...), FK::beep(440, 100)... registered as XS when the
 * interpreter starts (miniperl loads no compiled modules, so they are in it).
 * The plain part is made from <fk.h> by lang/common/fkapi.py (fkp_gen.h);
 * the calls with structs are here, as lists. FK.pm has the constants.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "EXTERN.h"
#include "perl.h"
#include "XSUB.h"

#include <fk.h>

#include "fkp_gen.h"

/* ---- by hand: the results as lists ---- */

#define RETURN_INTS(n, v)                                                                                     \
    do {                                                                                                      \
        SP -= items;                                                                                          \
        EXTEND(SP, n);                                                                                        \
        for (int i_ = 0; i_ < (n); i_++) mPUSHi((v)[i_]);                                                     \
        PUTBACK;                                                                                              \
        return;                                                                                               \
    } while (0)

/* (code, mods, hid), or nothing: code is the character, or an FK::KEY_ */
XS(fkp_key);
XS(fkp_key) {
    dXSARGS;
    fk_key_t k;
    if (!fk_key_get(&k)) XSRETURN_EMPTY;
    const int v[3] = {(int) k.code, k.mods, k.hid};
    RETURN_INTS(3, v);
}
XS(fkp_key_wait);
XS(fkp_key_wait) {
    dXSARGS;
    fk_key_t k;
    PerlIO_flush(PerlIO_stdout());
    fk_key_wait(&k);
    const int v[3] = {(int) k.code, k.mods, k.hid};
    RETURN_INTS(3, v);
}
/* (hid, down, mods), or nothing */
XS(fkp_key_event);
XS(fkp_key_event) {
    dXSARGS;
    fk_keyev_t e;
    if (!fk_key_event(&e)) XSRETURN_EMPTY;
    const int v[3] = {e.hid, e.down, e.mods};
    RETURN_INTS(3, v);
}
/* (x, y, buttons, wheel), or nothing */
XS(fkp_mouse);
XS(fkp_mouse) {
    dXSARGS;
    int v[4];
    if (!fk_mouse(&v[0], &v[1], &v[2], &v[3])) XSRETURN_EMPTY;
    RETURN_INTS(4, v);
}
/* (w, h, bpp, pitch, psram, doubled), or nothing in text */
XS(fkp_gfx_info);
XS(fkp_gfx_info) {
    dXSARGS;
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) XSRETURN_EMPTY;
    const int v[6] = {i.w, i.h, i.bpp, i.pitch, i.psram, i.doubled};
    RETURN_INTS(6, v);
}
/* (year, month, day, hour, minute, second), or nothing */
XS(fkp_rtc_get);
XS(fkp_rtc_get) {
    dXSARGS;
    fk_time_t t;
    if (fk_rtc_get(&t)) XSRETURN_EMPTY;
    const int v[6] = {t.year, t.mon, t.day, t.hour, t.min, t.sec};
    RETURN_INTS(6, v);
}
XS(fkp_rtc_set);
XS(fkp_rtc_set) {
    dXSARGS;
    if (items != 6) croak_xs_usage(cv, "year, month, day, hour, minute, second");
    const fk_time_t t = {(int) SvIV(ST(0)), (int) SvIV(ST(1)), (int) SvIV(ST(2)),
                         (int) SvIV(ST(3)), (int) SvIV(ST(4)), (int) SvIV(ST(5))};
    ST(0) = sv_2mortal(newSViv(fk_rtc_set(&t)));
    XSRETURN(1);
}
/* (state, position ms, length ms) */
XS(fkp_music_info);
XS(fkp_music_info) {
    dXSARGS;
    fk_music_t m;
    fk_music_info(&m);
    const int v[3] = {m.state, (int) m.pos_ms, (int) m.len_ms};
    RETURN_INTS(3, v);
}

/* from xs_init (perl_frank.c) */
void frank_fk_boot(pTHX) {
    fkp_gen_boot(aTHX);
    newXS("FK::key", fkp_key, __FILE__);
    newXS("FK::key_wait", fkp_key_wait, __FILE__);
    newXS("FK::key_event", fkp_key_event, __FILE__);
    newXS("FK::mouse", fkp_mouse, __FILE__);
    newXS("FK::Gfx::info", fkp_gfx_info, __FILE__);
    newXS("FK::Rtc::get", fkp_rtc_get, __FILE__);
    newXS("FK::Rtc::set", fkp_rtc_set, __FILE__);
    newXS("FK::Music::info", fkp_music_info, __FILE__);
}
