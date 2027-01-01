/*
 * Frank DEV Commander, DOS backend. Sorting adapted from frank-dev src/fs/fsx.c
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "rt.h"
#include "fs.h"
#include "screen.h"
#include "text.h"

/* INT 21h with long names, in UTF-8: path at DS:DX and DS:SI, other at ES:DI.
 * The memory for them is there only during the call, and programs have it. */
typedef struct { char path[FSX_PATH], other[FSX_PATH]; } names_t;

static bool names_open(uint16_t *seg) { return (*seg = dos_alloc_low(sizeof(names_t))) != 0; }

static int long_call(uint16_t seg, regs_t *r) {
    r->ds = r->es = seg;
    fdc_long_names(true);
    fdc_int(0x21,r);
    fdc_long_names(false);
    return r->carry ? (r->ax ? r->ax : 1) : 0;
}

static int long_path(int ax, const char *path, const char *other, regs_t *r) {
    uint16_t seg;
    char utf[FSX_PATH];
    if (!utf8_valid((const uint8_t *)path,strlen(path)) && strlen(path) < FSX_PATH/3) {
        dos_decode(path,utf);           /* from fs_native() */
        path = utf;
    }
    if (strlen(path) >= FSX_PATH || (other && strlen(other) >= FSX_PATH)) return FR_INVALID_NAME;
    if (!names_open(&seg)) return FR_MEMORY;
    const uint32_t at = (uint32_t)seg << 4;
    phys_write(at,path,strlen(path)+1);
    if (other) phys_write(at+offsetof(names_t,other),other,strlen(other)+1);
    r->ax = (uint16_t)ax;
    r->di = offsetof(names_t,other);
    const int err = long_call(seg,r);
    dos_free_low(seg);
    return err;
}

/* What the call writes to ES:DI is a path */
static int long_answer(int ax, uint16_t cx, const char *path, char *out, size_t cap) {
    uint16_t seg;
    if (!names_open(&seg)) return FR_MEMORY;
    const uint32_t at = (uint32_t)seg << 4;
    phys_write(at,path,strlen(path)+1);
    regs_t r = {.ax = (uint16_t)ax, .cx = cx, .di = offsetof(names_t,other)};
    int err = long_call(seg,&r);
    if (!err) {
        size_t n = 0;
        while (n < cap && (out[n] = (char)phys_read8(at+offsetof(names_t,other)+n)) != 0) n++;
        if (n == cap) err = FR_INVALID_NAME;
    }
    dos_free_low(seg);
    return err;
}

/* One of the calls for short names, or the one for long names in its place.
 * A search is completed and its DTA restored before descending into a child. */
static int path_call(int ax, const char *path, const char *dest, int *value) {
    regs_t r = {0};
    int to = 0x7100 | ax >> 8;
    switch (ax) {
        case 0x3d00: to = 0x716c; r.dx = 1; break;
        case 0x3c00: to = 0x716c; r.dx = 0x12; r.bx = 2; break;
        case 0x5b00: to = 0x716c; r.dx = 0x10; r.bx = 2; break;
        default: break;
    }
    int err = long_path(to,path,dest,&r);
    if (err != 0x7100) {
        if (!err && value) *value = ax == 0x4300 ? r.cx : r.ax;
        return err;
    }
    low_t *low = low_block();
    if (!dos_encode(path,low->path,sizeof low->path) ||
        (dest && !dos_encode(dest,low->other,sizeof low->other))) return FR_INVALID_NAME;
    r = (regs_t){.ax = (uint16_t)ax, .dx = LOW(path), .di = LOW(other)};
    err = dos_call(&r);
    if (!err && value) *value = ax == 0x4300 ? r.cx : r.ax;
    return err;
}

int fdc_open(const char *path) {
    int f;
    return path_call(0x3d00,path,NULL,&f) ? -1 : f;
}

int fdc_create(const char *path) {
    int f;
    return path_call(0x3c00,path,NULL,&f) ? -1 : f;
}

bool fdc_file(const char *path) { return !path_call(0x4300,path,NULL,NULL); }

bool fs_native(const char *path, char *out, size_t cap) {
    return !long_answer(0x7160,1,path,out,cap) || dos_encode(path,out,cap);
}

void fs_real(char path[FSX_PATH]) {
    char out[FSX_PATH];
    if (!long_answer(0x7160,2,path,out,sizeof out)) strcpy(path,out);
}

static int this_drive(void) {
    regs_t r = {.ax = 0x1900};
    fdc_int(0x21,&r);
    return lo(r.ax);
}

bool fs_cwd(int drive, char *path) {
    low_t *low = low_block();
    uint16_t seg;
    if (drive < 0) drive = this_drive();
    if (drive < 0 || drive >= FSX_DRIVES) return false;
    path[0] = 'A'+drive;
    path[1] = ':';
    path[2] = '\\';
    if (names_open(&seg)) {
        regs_t l = {.ax = 0x7147, .dx = (uint16_t)(drive+1)};
        bool ok = !long_call(seg,&l);
        if (ok) {
            size_t n = 3;
            while (n < FSX_PATH && (path[n] = (char)phys_read8(((uint32_t)seg << 4)+n-3)) != 0) n++;
            ok = n < FSX_PATH;
        }
        dos_free_low(seg);
        if (ok) return true;
    }
    regs_t r = {.ax = 0x4700, .dx = (uint16_t)(drive+1), .si = LOW(path)};
    memset(low->path,0,sizeof low->path);
    if (dos_call(&r) || !memchr(low->path,0,sizeof low->path)) return false;
    dos_decode(low->path,path+3);
    return true;
}

bool fs_chdir(const char *path) {
    if (path_call(0x3b00,path,NULL,NULL)) return false;
    regs_t r = {.ax = 0x0e00, .dx = (uint16_t)fsx_drive(path)};
    fdc_int(0x21,&r);
    return this_drive() == fsx_drive(path);
}

const char *last_dot(const char *s) {
    const char *dot = NULL;
    for (; *s; s++) if (*s == '.') dot = s;
    return dot;
}

const char *fsx_name(const char *path) {
    const char *name = path;
    for (; *path; path++) if (*path == '\\') name = path+1;
    return name;
}

/* Refuse what no file can have for a name, and the devices of DOS */
static bool valid_part(const char *s, size_t len) {
    char stem[9] = {0};
    size_t i = 0;
    for (size_t j = 0; j < len; j++) if ((uint8_t)s[j] < ' ' || strchr("\"*:<>?|",s[j])) return false;
    while (i < len && i < 8 && s[i] != '.') {
        stem[i] = s[i];
        i++;
    }
    if (i < len && s[i] != '.') return true;
    while (i && stem[i-1] == ' ') stem[--i] = 0;
    if (!strcasecmp(stem,"CON") || !strcasecmp(stem,"PRN") ||
        !strcasecmp(stem,"AUX") || !strcasecmp(stem,"NUL") || !strcasecmp(stem,"CLOCK$")) return false;
    if (i == 4 && stem[3] >= '0' && stem[3] <= '9' &&
        (!strncasecmp(stem,"COM",3) || !strncasecmp(stem,"LPT",3))) return false;
    return true;
}

bool fsx_join(const char *base, const char *rel, char *out) {
    char result[FSX_PATH];
    const char *p = rel;
    if (strlen(base) >= sizeof result) return false;
    strcpy(result,base);
    if (*p && p[1] == ':') {
        int d = (p[0] | 32)-'a';
        if (d < 0 || d >= FSX_DRIVES) return false;
        p += 2;
        if (*p == '\\' || *p == '/') result[0] = 'A'+d;
        else if (d != fsx_drive(base) && !fs_cwd(d,result)) return false;
    }
    if (*p == '\\' || *p == '/') result[3] = 0;
    while (*p) {
        if (*p == '/' || *p == '\\') { p++; continue; }
        const char *start = p;
        while (*p && *p != '/' && *p != '\\') p++;
        size_t n = p-start, used = strlen(result);
        if (n == 1 && *start == '.') continue;
        if (n == 2 && !memcmp(start,"..",2)) {
            while (used > 3 && result[used-1] != '\\') used--;
            result[used > 3 ? used-1 : 3] = 0;
            continue;
        }
        while (n && (start[n-1] == ' ' || start[n-1] == '.')) n--;     /* DOS and Windows drop them */
        if (!n || !valid_part(start,n) || used+1+n >= sizeof result) return false;
        if (used > 3) result[used++] = '\\';
        memcpy(result+used,start,n);
        result[used+n] = 0;
    }
    strcpy(out,result);
    return true;
}

bool fsx_is_dir(const char *path) {
    int a;
    if (fsx_is_root(path)) {
        char cwd[FSX_PATH];
        return fs_cwd(fsx_drive(path),cwd);
    }
    return !path_call(0x4300,path,NULL,&a) && (a & AM_DIR);
}
int fsx_mkdir(const char *path) { return path_call(0x3900,path,NULL,NULL); }

int fsx_attr(const char *path, int set) {
    int a = -1;
    if (set < 0) return path_call(0x4300,path,NULL,&a) ? -1 : a;
    regs_t r = {.bx = 1, .cx = (uint16_t)set};
    int err = long_path(0x7143,path,NULL,&r);
    if (err != 0x7100) return err;
    low_t *low = low_block();
    if (!dos_encode(path,low->path,sizeof low->path)) return FR_INVALID_NAME;
    r = (regs_t){.ax = 0x4301, .cx = (uint16_t)set, .dx = LOW(path)};
    return dos_call(&r);
}

bool fsx_space(int drive, uint32_t *total_kb, uint32_t *free_kb) {
    /* The call for FAT32, and the old one, which stops at 2 GB */
    low_t *low = low_block();
    memset(low->dta,0,sizeof low->dta);
    snprintf(low->path,sizeof low->path,"%c:\\",'A'+drive);
    regs_t r = {.ax = 0x7303, .cx = sizeof low->dta, .dx = LOW(path), .di = LOW(dta)};
    if (!dos_call(&r)) {
        uint32_t v[5];          /* its size, sectors, bytes, free and all clusters */
        memcpy(v,low->dta,sizeof v);
        if (v[1] && v[2] && v[4]) {
            const uint64_t cluster = (uint64_t)v[1]*v[2];
            *free_kb = (uint32_t)(v[3]*cluster/1024);
            *total_kb = (uint32_t)(v[4]*cluster/1024);
            return true;
        }
    }
    r = (regs_t){.ax = 0x3600, .dx = (uint16_t)(drive+1)};
    fdc_int(0x21,&r);
    if (r.ax == 0xffff) return false;
    const uint64_t cluster = (uint32_t)r.ax*r.cx;
    *free_kb = (uint32_t)(r.bx*cluster/1024);
    *total_kb = (uint32_t)(r.dx*cluster/1024);
    return true;
}

bool fsx_label(int drive, char *name) {
    low_t *low = low_block();
    regs_t r = {.ax = 0x2f00};
    fdc_int(0x21,&r);
    regs_t before = {.ax = 0x1a00, .dx = r.bx, .ds = r.es};
    r = (regs_t){.ax = 0x1a00, .dx = LOW(dta)};
    dos_call(&r);
    snprintf(low->path,sizeof low->path,"%c:\\*.*",'A'+drive);
    r = (regs_t){.ax = 0x4e00, .cx = 8, .dx = LOW(path)};
    bool ok = !dos_call(&r) && (low->dta[21] & 8);
    int n = 0;
    if (ok)
        for (const uint8_t *s = low->dta+30; *s && n < 11; s++) if (*s != '.') name[n++] = (char)*s;
    name[n] = 0;
    fdc_int(0x21,&before);
    return ok;
}

struct fsx_names { struct fsx_names *next; size_t used; char text[4000]; };

const char *fsx_keep(fsx_names_t **names, const char *s) {
    const size_t n = strlen(s)+1;
    if (n > sizeof (*names)->text) return NULL;
    if (!*names || sizeof (*names)->text-(*names)->used < n) {
        fsx_names_t *more = malloc(sizeof *more);
        if (!more) return NULL;
        more->next = *names;
        more->used = 0;
        *names = more;
    }
    char *to = (*names)->text+(*names)->used;
    (*names)->used += n;
    return memcpy(to,s,n);
}

void fsx_forget(fsx_names_t **names) {
    while (*names) {
        fsx_names_t *next = (*names)->next;
        free(*names);
        *names = next;
    }
}

fsx_entry_t *fsx_list_add(fsx_list_t *l, const char *name) {
    if (l->n == l->cap) {
        int cap = l->cap ? 2*l->cap : 32;
        fsx_entry_t *e = realloc(l->e,cap*sizeof *e);
        if (!e) return NULL;
        l->cap = cap;
        l->e = e;
    }
    name = fsx_keep(&l->names,name);
    if (!name) return NULL;
    fsx_entry_t *e = &l->e[l->n++];
    memset(e,0,sizeof *e);
    e->name = name;
    e->width = (uint16_t)utf8_len(name);
    return e;
}

static bool wanted(const char *name, int attr, bool hidden) {
    return *name && !(attr & 8) && (hidden || !(attr & 6)) && strcmp(name,".") && strcmp(name,"..");
}

/* By AX=714Eh: 0x7100 if the drive has it not */
static int list_long(fsx_list_t *l, const char *path, bool hidden) {
    struct { char pattern[FSX_PATH+4]; uint8_t found[318]; } *b = malloc(sizeof *b);
    const uint16_t seg = b ? dos_alloc_low(sizeof *b) : 0;
    const uint32_t at = (uint32_t)seg << 4;
    int err = FR_MEMORY;
    if (seg) {
        snprintf(b->pattern,sizeof b->pattern,"%s%s*.*",path,fsx_is_root(path) ? "" : "\\");
        phys_write(at,b->pattern,strlen(b->pattern)+1);
        regs_t r = {.ax = 0x714e, .cx = 0x37, .si = 1, .di = sizeof b->pattern};
        err = long_call(seg,&r);
        const uint16_t handle = r.ax;
        const bool open = !err;
        while (!err) {
            phys_read(at+sizeof b->pattern,b->found,sizeof b->found);
            char *alias = (char *)b->found+0x130, *name = (char *)b->found+0x2c, decoded[40];
            alias[12] = 0;
            if (r.cx) dos_decode(alias,decoded), name = decoded;    /* too long for the record */
            if (wanted(name,b->found[0],hidden)) {
                fsx_entry_t *e = fsx_list_add(l,name);
                if (!e) { err = FR_MEMORY; break; }
                strcpy(e->alias,alias);
                e->attr = b->found[0];
                memcpy(&e->time,b->found+20,2);
                memcpy(&e->date,b->found+22,2);
                memcpy(&e->size,b->found+32,4);
            }
            dos_yield();
            r = (regs_t){.ax = 0x714f, .bx = handle, .si = 1, .di = sizeof b->pattern};
            err = long_call(seg,&r);
        }
        if (open) {
            r = (regs_t){.ax = 0x71a1, .bx = handle};
            fdc_int(0x21,&r);
        }
        dos_free_low(seg);
    }
    free(b);
    return err == 18 || err == 2 ? 0 : err;
}

int fsx_list_read(fsx_list_t *l, const char *path, bool hidden) {
    low_t *low = low_block();
    fsx_list_free(l);
    if (!fsx_is_root(path)) {
        fsx_entry_t *up = fsx_list_add(l,"..");
        if (!up) return FR_MEMORY;
        up->attr = AM_DIR;
        strcpy(up->alias,"..");
    }
    int err = list_long(l,path,hidden);
    if (err != 0x7100) {
        if (err) fsx_list_free(l);
        return err;
    }
    if (!dos_encode(path,low->path,sizeof low->path-4)) { fsx_list_free(l); return FR_INVALID_NAME; }
    if (!fsx_is_root(path)) strcat(low->path,"\\");
    strcat(low->path,"*.*");
    regs_t r = {.ax = 0x2f00};
    fdc_int(0x21,&r);
    regs_t before = {.ax = 0x1a00, .dx = r.bx, .ds = r.es};
    r = (regs_t){.ax = 0x1a00, .dx = LOW(dta)};
    dos_call(&r);
    r = (regs_t){.ax = 0x4e00, .cx = 0x37, .dx = LOW(path)};
    for (;;) {
        err = dos_call(&r);
        if (err) {
            if (err == 18 || err == 2) err = 0;
            break;
        }
        char *name = (char *)low->dta+30, decoded[40];
        name[12] = 0;
        if (wanted(name,low->dta[21],hidden)) {
            dos_decode(name,decoded);
            fsx_entry_t *e = fsx_list_add(l,decoded);
            if (!e) { err = FR_MEMORY; break; }
            strcpy(e->alias,name);
            e->attr = low->dta[21];
            memcpy(&e->time,low->dta+22,2);
            memcpy(&e->date,low->dta+24,2);
            memcpy(&e->size,low->dta+26,4);
        }
        dos_yield();
        r.ax = 0x4f00;
    }
    fdc_int(0x21,&before);
    if (err) fsx_list_free(l);
    return err;
}

static fsx_sort_t sort_by;

static const char *ext_of(const char *n) {
    const char *d = last_dot(n);
    return d && d != n ? d + 1 : "";
}

static int ci_cmp(const char *a, const char *b) {
    for (;; a++, b++) {
        int ca = (uint8_t)*a, cb = (uint8_t)*b;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb || !ca) return ca - cb;
    }
}

static int cmp(const void *pa, const void *pb) {
    const fsx_entry_t *a = pa, *b = pb;
    if (!strcmp(a->name, "..")) return -1;
    if (!strcmp(b->name, "..")) return 1;
    const int da = (a->attr & AM_DIR) != 0, db = (b->attr & AM_DIR) != 0;
    if (da != db) return db - da;                  /* directories first */
    int r = 0;
    switch (sort_by) {
        case FSX_BY_EXT: r = ci_cmp(ext_of(a->name), ext_of(b->name)); break;
        case FSX_BY_TIME: {
            const uint32_t ta = (uint32_t)a->date << 16 | a->time, tb = (uint32_t)b->date << 16 | b->time;
            r = ta < tb ? 1 : ta > tb ? -1 : 0;      /* newest first */
            break;
        }
        case FSX_BY_SIZE: r = a->size < b->size ? 1 : a->size > b->size ? -1 : 0; break;
        default: break;
    }
    return r ? r : ci_cmp(a->name, b->name);
}

void fsx_list_sort(fsx_list_t *l, fsx_sort_t by) {
    if (by == FSX_UNSORTED || l->n < 2) return;
    sort_by = by;
    /* Shell sort, no dependency on a hosted libc. */
    for (int gap = l->n / 2; gap; gap /= 2) {
        for (int i = gap; i < l->n; i++) {
            fsx_entry_t tmp = l->e[i];
            int j = i;
            while (j >= gap && cmp(&l->e[j-gap], &tmp) > 0) {
                l->e[j] = l->e[j-gap];
                j -= gap;
            }
            l->e[j] = tmp;
        }
        dos_yield();
    }
}

void fsx_list_free(fsx_list_t *l) {
    fsx_forget(&l->names);
    free(l->e);
    memset(l, 0, sizeof *l);
}


enum { SKIPPED = -1, CANCELLED = -2, REPLACE_FAILED = -3, CLEANUP_FAILED = -4 };
const char *fsx_error(int err) {
    switch (err) {
        case 2: return "File not found";
        case 3: return "Path not found";
        case 5: return "Access denied";
        case 8: return "Not enough memory";
        case 15: return "Invalid drive";
        case 19: return "Write protected";
        case 21: return "Drive not ready";
        case 80: return "Already exists";
        case 112: return "Disk full or write failed";
        case FR_INVALID_NAME: return "Invalid path or destination";
        case REPLACE_FAILED: return "Cannot restore original. See FDC*.BAK at destination.";
        case CLEANUP_FAILED: return "Old file retained as FDC*.BAK at destination.";
        default: return "DOS operation failed";
    }
}

static int rename_path(const char *src,const char *dst) {
    return path_call(0x5600,src,dst,NULL);
}
static int unlink_file(const char *src) { return path_call(0x4100,src,NULL,NULL); }

/* Keep the old target until the copy has completed. Never truncate a file
 * in place, even when source and destination are aliases of the same file. */
static int sibling(const char *dst, char *name, const char *ext, int *fd) {
    size_t n = fsx_name(dst)-dst;
    if (n+13 > FSX_PATH) return FR_INVALID_NAME;
    memcpy(name,dst,n);
    for (unsigned i=0; i<1000; i++) {
        snprintf(name+n,13,"FDC%05u.%s",i,ext);
        if (!strcasecmp(name,dst)) continue;
        if (fd) {
            int err = path_call(0x5b00,name,NULL,fd);
            if (err != 80) return err;
        } else {
            int err = path_call(0x4300,name,NULL,NULL);
            if (err) return err == 2 ? 0 : err;
        }
    }
    return 80;
}

static int install(const char *src, const char *name, bool replace) {
    if (!replace) return rename_path(src,name);
    /* The name that the old one has: it may have been given by its short one */
    char backup[FSX_PATH], dst[FSX_PATH];
    strcpy(dst,name);
    fs_real(dst);
    int err = sibling(dst,backup,"BAK",NULL);
    if (!err) err = rename_path(dst,backup);
    if (err) return err;
    err = rename_path(src,dst);
    if (err) return rename_path(backup,dst) ? REPLACE_FAILED : err;
    return unlink_file(backup) ? CLEANUP_FAILED : 0;
}

static int copy_file(fsx_op_t *op, const char *src, const char *dst, bool replace) {
    char tmp[FSX_PATH];
    int in, out, err = path_call(0x3d00,src,NULL,&in);
    if (err) return err;
    int32_t size = fdc_length(in);
    if (size < 0) { fdc_close(in); return 1; }
    err = sibling(dst,tmp,"TMP",&out);
    if (err) { fdc_close(in); return err; }
    uint8_t *data = malloc(16384);
    if (!data) err = FR_MEMORY;
    int32_t done = 0;
    while (!err) {
        if (!op->progress(op->ctx,src,done,size)) { err = CANCELLED; break; }
        if (done == size) break;
        int chunk = size-done > 16384 ? 16384 : size-done;
        if (fdc_read(in,data,chunk) != chunk) { err = 1; break; }
        if (fdc_write(out,data,chunk) != chunk) { err = 112; break; }
        done += chunk;
    }
    free(data);
    regs_t r = {.ax = 0x5700, .bx = (uint16_t)in};
    if (!err && !dos_call(&r)) {
        r.ax = 0x5701;
        r.bx = (uint16_t)out;
        dos_call(&r);
    }
    fdc_close(in);
    if (fdc_close(out) && !err) err = 112;
    if (!err) err = install(tmp,dst,replace);
    if (err) unlink_file(tmp);
    return err;
}

enum action { COPY, MOVE, DELETE_TREE };
typedef struct {
    fsx_list_t list;
    char from[FSX_PATH], to[FSX_PATH];
} level_t;

static int tree(fsx_op_t *op, const char *src, const char *dst, enum action what) {
    int attr, target = 0;
    if (fsx_is_root(src)) return FR_DENIED;
    int err = path_call(0x4300,src,NULL,&attr);
    if (err) return err;
    bool dir = attr & AM_DIR;
    if (!op->progress(op->ctx,src,0,0)) return CANCELLED;
    if (what == DELETE_TREE && !dir) return unlink_file(src);
    if (what != DELETE_TREE) {
        size_t n = strlen(src);
        /* other small and capital letters */
        if (what == MOVE && !strcasecmp(src,dst) && strcmp(src,dst)) return rename_path(src,dst);
        if (!strncasecmp(src,dst,n) && (!dst[n] || dst[n] == '\\')) return FR_INVALID_NAME;
        int status = path_call(0x4300,dst,NULL,&target);
        bool exists = status == 0;
        if (!exists && status != 2) return status;
        if (exists && (dir != !!(target & AM_DIR) || (!dir && (target & 1)))) return FR_DENIED;
        if (!dir && exists && !op->overwrite_all) {
            int answer = op->exists(op->ctx,dst);
            if (answer == 1) op->overwrite_all = true;
            if (answer == 2) return SKIPPED;
            if (answer == 3) return CANCELLED;
        }
        if (what == MOVE && fsx_drive(src) == fsx_drive(dst) && (!dir || !exists))
            return install(src,dst,exists);
        if (!dir) {
            err = copy_file(op,src,dst,exists);
            return !err && what == MOVE ? unlink_file(src) : err;
        }
        if (!exists && (err = fsx_mkdir(dst))) return err;
    }
    /* Snapshot each directory before changes. A skipped move must leave
     * that file and all its parent directories intact. */
    level_t *level = calloc(1,sizeof *level);
    if (!level) return FR_MEMORY;
    err = fsx_list_read(&level->list,src,true);
    bool skipped = false;
    for (int i=0; !err && i<level->list.n; i++) {
        const char *name = level->list.e[i].name;
        if (!strcmp(name,"..")) continue;
        if (!fsx_join(src,name,level->from) ||
            (dst && !fsx_join(dst,name,level->to))) { err = FR_INVALID_NAME; break; }
        err = tree(op,level->from,dst ? level->to : NULL,what);
        if (err == SKIPPED) skipped = true, err = 0;
    }
    fsx_list_free(&level->list);
    free(level);
    if (err) return err;
    if (skipped) return SKIPPED;
    return what == COPY ? 0 : path_call(0x3a00,src,NULL,NULL);
}

static int transfer(fsx_op_t *op, const char *src, const char *dst, enum action what) {
    op->cancelled = false;
    int err = tree(op,src,dst,what);
    if (err == CANCELLED) op->cancelled = true;
    return err == SKIPPED ? 0 : err;
}
int fsx_move(fsx_op_t *op, const char *src, const char *dst) { return transfer(op,src,dst,MOVE); }
int fsx_copy(fsx_op_t *op, const char *src, const char *dst) { return transfer(op,src,dst,COPY); }
int fsx_delete(fsx_op_t *op, const char *src) { return transfer(op,src,NULL,DELETE_TREE); }

bool fsx_exists(const char *path) {
    return fsx_is_root(path) || !path_call(0x4300,path,NULL,NULL);
}

void fsx_parent(char *path) {
    size_t n = fsx_name(path)-path;
    if (n >= 3) path[n > 3 ? n-1 : 3] = 0;
}

int fs_temp(const char *near, char *out, const char *ext, int *fd) {
    return sibling(near,out,ext,fd);
}

int fs_publish(const char *tmp, const char *dest) {
    int attr;
    int err = path_call(0x4300,dest,NULL,&attr);
    if (err && err != 2) return err;
    if (!err && (attr & (AM_DIR | 1))) return FR_DENIED;
    return install(tmp,dest,!err);
}

int fs_unlink(const char *path) { return unlink_file(path); }
