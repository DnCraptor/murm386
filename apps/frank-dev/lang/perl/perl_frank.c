/*
 * frank-dev — Perl 5 (third_party/perl, Larry Wall's and its porters', the
 * Artistic licence or GPL) as a program on the card: miniperl, which is Perl
 * whole without loading compiled modules, so the modules written in Perl
 * (/frankdev/lang/perl/lib) and the package FK (the board's API, fk_perl.c)
 * are what it has besides the language.
 *
 *   perl.elf script.pl [args]    the script
 *   perl.elf                     a prompt: a line is run, its value printed
 *
 * Here: main; the op loop with the board's turn (Ctrl+C, the watchdog); an
 * error to the IDE (fk_error_at); and the POSIX Perl takes for granted over
 * what the board has: file descriptors over its FILE * (0..2 the console),
 * stat, an environment (posix_frank.c); no processes, signals, users or
 * locales (they fail, or answer as a lone user would).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define PERL_IN_MINIPERLMAIN_C
#include "EXTERN.h"
#include "perl.h"
#include "XSUB.h"

#include <fk.h>

void frank_fk_boot(pTHX);           /* fk_perl.c: the package FK */
XS(fkp_died);

int do_spawn(char *cmd);            /* posix_frank.c */

/* system LIST: its words as one line, which fails as system does (posix_frank.c) */
int do_aspawn(void *really, void **mark, void **sp) {
    dTHX;
    (void) really;
    SV **m = (SV **) mark, **s = (SV **) sp;
    SV *line = sv_2mortal(newSVpvs(""));
    while (++m <= s) {
        if (SvCUR(line)) sv_catpvs(line, " ");
        sv_catsv(line, *m);
    }
    return do_spawn(SvPV_nolen(line));
}

/* ---- the run ---- */

/* the op loop: Perl's own, with the board's turn every 5 ms */
static int frank_runops(pTHX) {
    OP *op = PL_op;
    unsigned tick = 0;
    unsigned long long next = 0;
    while ((PL_op = op = op->op_ppaddr(aTHX))) {
        if (!(++tick & 1023)) {
            const unsigned long long now = fk_time_us();
            if (now >= next) next = now + 5000, fk_yield();
        }
    }
    PERL_ASYNC_CHECK();
    TAINT_NOT;
    return 0;
}

static void xs_init(pTHX) {
    dXSUB_SYS;
    frank_fk_boot(aTHX);
    newXS("FK::_died", fkp_died, __FILE__);
}

/* the message of a die no eval caught (FK::_died, from $SIG{__DIE__}) */
static char died[256];

XS(fkp_died);
XS(fkp_died) {
    dXSARGS;
    if (items >= 1) snprintf(died, sizeof died, "%s", SvPV_nolen(ST(0)));
    XSRETURN_EMPTY;
}

/* "message at FILE line N." (the last such): the IDE goes there */
static void tell_ide(pTHX) {
    extern const char *frank_first_error(void);   /* posix_frank.c */
    const char *m = died;
    if (!*m) m = frank_first_error();   /* a compilation's: the first one it printed */
    if (!*m) {
        SV *e = ERRSV;
        if (!e || !SvTRUE(e)) return;
        m = SvPV_nolen(e);
    }
    const char *at = NULL;
    for (const char *p = m; (p = strstr(p, " at ")); p += 4)
        if (strstr(p, " line ")) at = p;
    char msg[160], file[160];
    int line = 0;
    if (at && sscanf(at, " at %159[^ ] line %d", file, &line) == 2) {
        snprintf(msg, sizeof msg, "%.*s", (int) (at - m), m);
        fk_error_at(file, line, msg);
    } else {
        snprintf(msg, sizeof msg, "%s", m);
        char *nl = strchr(msg, '\n');
        if (nl) *nl = 0;
        fk_error_at(NULL, 0, msg);
    }
}

/* the prompt: a line, eval'ed, its value shown (lines ending in { , ( or \ go on) */
static const char repl[] =
    "$| = 1; print \"Perl $^V for frank-dev: use FK; Ctrl+D or 'exit' ends.\\n\";"
    "my $src = '';"
    "while (1) {"
    "  print $src eq '' ? '> ' : '| ';"
    "  my $l = <STDIN>; last unless defined $l;"
    "  $src .= $l; next if $l =~ /[{(,\\\\]\\s*$/;"
    "  my @r = eval \"no strict; $src\"; $src = '';"
    "  if ($@) { print $@; next }"
    "  print join(' ', map { defined $_ ? $_ : 'undef' } @r), \"\\n\" if @r && defined $r[0];"
    "}";

static PerlInterpreter *my_perl;

int main(int argc, char **argv) {
    char *v[64];
    int n = 0;
    v[n++] = "perl";
    if (argc < 2) {
        v[n++] = "-e";
        v[n++] = (char *) repl;
    }
    for (int i = 1; i < argc && n < 63; i++) v[n++] = argv[i];
    v[n] = NULL;
    argc = n, argv = v;
    char **env = environ;
    PERL_SYS_INIT3(&argc, &argv, &env);
    my_perl = perl_alloc();
    if (!my_perl) return 1;
    perl_construct(my_perl);
    PL_perl_destruct_level = 0;
    PL_exit_flags |= PERL_EXIT_DESTRUCT_END;
    PL_runops = frank_runops;
    int status = 255;
    if (!perl_parse(my_perl, xs_init, argc, argv, NULL)) {
        /* a die outside any eval is noted for the IDE (a script's own $SIG{__DIE__} replaces this) */
        eval_pv("$SIG{__DIE__} = sub { FK::_died($_[0]) unless $^S };", FALSE);
        perl_run(my_perl);
    }
    status = STATUS_EXIT;
    if (status) tell_ide(aTHX);
    PerlIO_flush(PerlIO_stdout());
    perl_destruct(my_perl);
    perl_free(my_perl);
    PERL_SYS_TERM();
    return status;
}
