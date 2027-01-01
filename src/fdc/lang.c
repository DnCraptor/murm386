/*
 * frank-dev — the languages on the card (see lang.h).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * languages.ini, a section a language:
 *
 *   [python]                     the command: "python", "python x.py"
 *   name = MicroPython 1.24
 *   elf = micropython.elf        in /frankdev/lang (or a full path)
 *   ext = .py                    Enter, run and Ctrl+F9 on these
 *   stack = 64                   KB (more: on a stack in PSRAM)
 *   repl = yes
 *   build = gcc                  no interpreter: the firmware's gcc builds it
 *                                (gcc -o OUT.elf SCRIPT: assembly, by fkas), then it runs
 *   output = c                   the interpreter is a translator: it writes C
 *   cflags = -I/frankdev/lang/x  (SCRIPT OUT.c), which TinyCC then runs with
 *                                these flags (Pascal: p2c)
 *   case = yes                   no: keywords in any case
 *   comment = #                  up to two line comments ("REM" is a word)
 *   block = """ """              up to two block comment pairs
 *   strings = "'
 *   keywords = and as assert ... (the line again for more)
 *
 * A line starting with ; or # is a comment (not after a value: "comment = ;"
 * is Lisp's). The file is kept in PSRAM, cut into the strings lang_t points at.
 */
#include "rt.h"
#include "lang.h"

#include "fs.h"

struct lang_state {
    lang_t *langs;              /* LANG_MAX of them (the keywords are many) */
    int nlang;
    char *text;                 /* the file, cut up */
    char folder[128];
};
#define S ((struct lang_state *)fdc_block[FDC_LANG])
#define langs (S->langs)
#define nlang (S->nlang)
#define text (S->text)
#define folder (S->folder)
FDC_STATE(struct lang_state, FDC_LANG);
static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}

/* the next word of *s, cut off (NULL: none) */
static char *word(char **s) {
    char *p = *s;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return NULL;
    char *w = p;
    while (*p && *p != ' ' && *p != '\t') p++;
    if (*p) *p++ = 0;
    *s = p;
    return w;
}

static void set(lang_t *l, const char *k, char *v) {
    if (!strcasecmp(k, "name")) l->name = v;
    else if (!strcasecmp(k, "elf")) l->elf = v;
    else if (!strcasecmp(k, "ext")) l->ext = v;
    else if (!strcasecmp(k, "stack")) l->stack_kb = (unsigned)atoi(v);
    else if (!strcasecmp(k, "repl")) l->repl = !strcasecmp(v, "yes") || !strcmp(v, "1");
    else if (!strcasecmp(k, "output")) l->to_c = !strcasecmp(v, "c");
    else if (!strcasecmp(k, "build")) l->gcc = !strcasecmp(v, "gcc");
    else if (!strcasecmp(k, "cflags")) l->cflags = v;
    else if (!strcasecmp(k, "case")) l->nocase = !strcasecmp(v, "no") || !strcmp(v, "0");
    else if (!strcasecmp(k, "strings")) l->quotes = v;
    else if (!strcasecmp(k, "comment")) {
        for (int i = 0; i < 2; i++) l->line[i] = word(&v);
    } else if (!strcasecmp(k, "block")) {
        for (int i = 0; i < 2; i++) {
            l->bopen[i] = word(&v);
            l->bclose[i] = l->bopen[i] ? word(&v) : NULL;
            if (!l->bclose[i]) l->bopen[i] = NULL;
        }
    } else if (!strcasecmp(k, "keywords")) {
        char *w;
        while ((w = word(&v)) != NULL && l->nkw < LANG_KW_MAX) l->kw[l->nkw++] = w;
    }
}

static void parse(void) {
    nlang = 0;
    lang_t *l = NULL;
    for (char *p = text; p && *p;) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        char *s = trim(p);
        p = nl ? nl + 1 : NULL;
        if (!*s || *s == ';' || *s == '#') continue;
        if (*s == '[') {
            char *e = strchr(s, ']');
            if (!e || nlang == LANG_MAX) {
                l = NULL;
                continue;
            }
            *e = 0;
            l = &langs[nlang++];
            memset(l, 0, sizeof *l);
            l->id = trim(s + 1);
            l->name = l->id;
            l->stack_kb = 64;
            continue;
        }
        char *eq = strchr(s, '=');
        if (!l || !eq) continue;
        *eq = 0;
        set(l, trim(s), trim(eq + 1));
    }
    if (nlang && nlang<LANG_MAX && !lang_by_cmd("lua"))
        langs[nlang++]=(lang_t){.id="lua",.ext=".lua",.name="Lua",.elf="FDLUA.COM",.repl=true,.stack_kb=64};
    for (int i = 0; i < nlang; i++)
        if (!langs[i].ext) langs[i].ext = "";
}

/* Read from the card at startup and on Ctrl+R. LFN open is available
 * even though DOS directory enumeration uses short names. */
const char *lang_dir(void) { return folder; }
void lang_done(void) {
    free(text);
    free(langs);
    text = NULL;
    langs = NULL;
    nlang = 0;
}

static bool read_ini(const char *dir) {
    const char *names[] = {"LANGUAGES.INI", "LANGUA~1.INI", "LANG.INI"};
    for (int i=0; i<3; i++) {
        char path[128];
        if (snprintf(path,sizeof path,"%s\\%s",dir,names[i]) >= (int)sizeof path) continue;
        int fd = fdc_open(path);
        if (fd < 0) continue;
        int len = fdc_length(fd);
        char *p = len > 0 && len <= 65536 ? malloc(len+1) : NULL;
        bool ok = p && fdc_read(fd,p,len) == len;
        fdc_close(fd);
        if (!ok) { free(p); continue; }
        p[len] = 0;
        text = p;
        strcpy(folder,dir);
        parse();
        if (nlang) return true;
        free(text);
        text = NULL;
    }
    return false;
}

void lang_init(char drive) {
    lang_done();
    langs = calloc(LANG_MAX,sizeof *langs);
    if (!langs) return;
    char dir[128];
    if (!dos_getenv_copy("FRANK_LANG",dir,sizeof dir) && dir[0] && read_ini(dir)) return;
    const char *where[] = {"\\FRANKDEV\\LANG","\\DEV\\LANG","\\LANG"};
    for (int i=0; i<3; i++) {
        snprintf(dir,sizeof dir,"%c:%s",drive,where[i]);
        if (read_ini(dir)) return;
    }
    snprintf(folder,sizeof folder,"%c:\\DEV\\LANG",drive);
    /* A tools-only installation can also put the interpreters on PATH. */
    static const char defaults[] =
        "[basic]\n"
        "elf = bbcbasic.elf\n"
        "ext = .bas .bbc\n"
        "stack = 512\n"
        "repl = yes\n"
        "[python]\n"
        "elf = micropython.elf\n"
        "ext = .py\n"
        "stack = 512\n"
        "repl = yes\n"
        "[js]\n"
        "elf = quickjs.elf\n"
        "ext = .js .mjs\n"
        "stack = 256\n"
        "repl = yes\n"
        "[lisp]\n"
        "elf = ulisp.elf\n"
        "ext = .lsp .lisp\n"
        "stack = 512\n"
        "repl = yes\n"
        "[pascal]\n"
        "elf = p2c.elf\n"
        "ext = .pas .pp\n"
        "output = c\n"
        "cflags = -w -I/frankdev/lang/pascal/include /frankdev/lang/pascal/pascalrt.o\n"
        "stack = 64\n"
        "[forth]\n"
        "elf = pforth.elf\n"
        "ext = .fth .fs .4th\n"
        "stack = 64\n"
        "repl = yes\n"
        "[wren]\n"
        "elf = wren.elf\n"
        "ext = .wren\n"
        "stack = 256\n"
        "repl = yes\n"
        "[asm]\n"
        "build = gcc\n"
        "ext = .s .asm\n"
        "[java]\n"
        "elf = java.elf\n"
        "ext = .java .class .jar\n"
        "stack = 256\n"
        "[perl]\n"
        "elf = perl.elf\n"
        "ext = .pl .pm\n"
        "stack = 256\n"
        "repl = yes\n"
        "[tcl]\n"
        "elf = tcl.elf\n"
        "ext = .tcl\n"
        "stack = 64\n"
        "repl = yes\n"
        "[berry]\n"
        "elf = berry.elf\n"
        "ext = .be\n"
        "stack = 64\n"
        "repl = yes\n"
        "[scheme]\n"
        "elf = scheme.elf\n"
        "ext = .scm .ss\n"
        "stack = 256\n"
        "repl = yes\n";
    text = malloc(sizeof defaults);
    if (text) { memcpy(text,defaults,sizeof defaults); parse(); }
}

const lang_t *lang_get(int i) { return i >= 0 && i < nlang ? &langs[i] : NULL; }

int lang_index(const lang_t *l) { return l ? (int)(l - langs) : -1; }

const lang_t *lang_by_path(const char *path) {
    const char *d = last_dot(path);
    if (!d || strchr(d, '/')) return NULL;
    /* Truncated extensions of long file names in a DOS 8.3 listing. */
    if (!strcasecmp(d,".wre")) d = ".wren";
    if (!strcasecmp(d,".jav")) d = ".java";
    if (!strcasecmp(d,".cla")) d = ".class";
    if (!strcasecmp(d,".lis")) d = ".lisp";
    const size_t n = strlen(d);
    for (int i = 0; i < nlang; i++) {
        /* ".py .pyw": a whole word of the list */
        char ext[256];
        snprintf(ext, sizeof ext, "%s", langs[i].ext);
        char *s = ext, *w;
        while ((w = word(&s)) != NULL)
            if (strlen(w) == n && !strcasecmp(w, d)) return &langs[i];
    }
    return NULL;
}

const lang_t *lang_by_cmd(const char *cmd) {
    for (int i = 0; i < nlang; i++)
        if (!strcasecmp(langs[i].id, cmd)) return &langs[i];
    return NULL;
}
