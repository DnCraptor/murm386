/*
 * Frank DEV Commander, DOS backend. Sorting adapted from frank-dev src/fs/fsx.c
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "fs.h"
#include "screen.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <dos.h>
#include <dos_mem.h>
#include <dos_yield.h>
#include <fcntl.h>
#include <io.h>

/* Guest addresses passed to DOS must be in conventional memory.
 * A search is completed and its DTA restored before descending into a child. */
struct transfer {
    char path[128], other[128];
    uint8_t dta[64], tail[128];
    uint16_t params[11];
    uint8_t fcb[2][37];
};
static struct transfer *buf;
static uint16_t seg;
#define OFF(x) offsetof(struct transfer,x)

bool fs_init(void) {
    buf = dos_alloc_low(sizeof *buf);
    if (!buf) return false;
    seg = dos_ptr_segment(buf);
    if (!seg) dos_free_low(buf);
    return seg != 0;
}
void fs_close(void) { dos_free_low(buf); }

static int call(union REGS *r) {
    struct SREGS s;
    segread(&s);
    s.ds = s.es = seg;
    int386x(0x21,r,r,&s);
    return r->x.cflag ? (r->w.ax ? r->w.ax : 1) : 0;
}

static int path_call(int ax, const char *path, const char *dest, int *value) {
    union REGS r = {0};
    if (!dos_encode(path,buf->path,sizeof buf->path) ||
        (dest && !dos_encode(dest,buf->other,sizeof buf->other))) return FR_INVALID_NAME;
    r.w.ax = ax;
    r.w.dx = OFF(path);
    r.w.di = OFF(other);
    int err = call(&r);
    if (!err && value) *value = ax == 0x4300 ? r.w.cx : r.w.ax;
    return err;
}

bool fs_cwd(int drive, char *path) {
    union REGS r = {0};
    if (drive < 0) {
        r.h.ah = 0x19;
        int386(0x21,&r,&r);
        drive = r.h.al;
    }
    if (drive < 0 || drive >= FSX_DRIVES) return false;
    r.h.ah = 0x47;
    r.h.dl = drive+1;
    r.w.si = OFF(path);
    memset(buf->path,0,sizeof buf->path);
    if (call(&r) || !memchr(buf->path,0,sizeof buf->path)) return false;
    path[0] = 'A'+drive;
    path[1] = ':';
    path[2] = '\\';
    dos_decode(buf->path,path+3);
    return true;
}

bool fs_chdir(const char *path) {
    if (path_call(0x3b00,path,NULL,NULL)) return false;
    union REGS r = {0};
    r.h.ah = 0x0e;
    r.h.dl = fsx_drive(path);
    int386(0x21,&r,&r);
    r.h.ah = 0x19;
    int386(0x21,&r,&r);
    return r.h.al == fsx_drive(path);
}

/* FCOM consumes the original /C command tail (quoting, pipes, redirection).
 * Never pass it through an argv re-quoting routine. */
int fs_shell(const char *line) {
    memset(buf,0,sizeof *buf);
    strcpy(buf->path,"COMMAND.COM");
    memcpy(buf->tail+1," /C ",4);
    if (!dos_encode(line,(char *)buf->tail+5,123)) return FR_INVALID_NAME;
    size_t n = strlen((char *)buf->tail+1);
    buf->tail[0] = n;
    buf->tail[n+1] = '\r';
    buf->params[1] = OFF(tail);
    buf->params[3] = OFF(fcb[0]);
    buf->params[5] = OFF(fcb[1]);
    buf->params[2] = buf->params[4] = buf->params[6] = seg;
    union REGS r = {0};
    r.w.ax = 0x4b00;
    r.w.dx = OFF(path);
    r.w.bx = OFF(params);
    int error = call(&r);
    if (error) return error;
    r.w.ax = 0x4d00;
    int386(0x21,&r,&r);
    return 0;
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

/* Refuse names which DOS would silently truncate or interpret as devices. */
static bool valid_part(const char *s, size_t len) {
    char stem[9] = {0};
    size_t i = 0;
    while (i < len && s[i] != '.') {
        if (i == 8) return false;
        stem[i] = s[i];
        i++;
    }
    if (!i || (i < len && (len-i > 4 || len-i == 1))) return false;
    for (size_t j = 0; j < len; j++)
        if (strchr(" \"*+,/:;<=>?[\\]|",s[j]) || (s[j] == '.' && j != i)) return false;
    if (!strcasecmp(stem,"CON") || !strcasecmp(stem,"PRN") ||
        !strcasecmp(stem,"AUX") || !strcasecmp(stem,"NUL") || !strcasecmp(stem,"CLOCK$")) return false;
    if (i == 4 && stem[3] >= '0' && stem[3] <= '9' &&
        (!strncasecmp(stem,"COM",3) || !strncasecmp(stem,"LPT",3))) return false;
    return true;
}

bool fsx_join(const char *base, const char *rel, char *out) {
    char name[128], result[128];
    if (!dos_encode(rel,name,sizeof name) || !dos_encode(base,result,sizeof result)) return false;
    char *p = name;
    if (*p && p[1] == ':') {
        int d = (p[0] | 32)-'a';
        if (d < 0 || d >= FSX_DRIVES) return false;
        p += 2;
        if (*p == '\\' || *p == '/') result[0] = 'A'+d;
        else if (d != fsx_drive(base)) {
            if (!fs_cwd(d,out) || !dos_encode(out,result,sizeof result)) return false;
        }
    }
    if (*p == '\\' || *p == '/') result[3] = 0;
    while (*p) {
        if (*p == '/' || *p == '\\') { p++; continue; }
        char *start = p;
        while (*p && *p != '/' && *p != '\\') p++;
        size_t n = p-start, used = strlen(result);
        if (n == 1 && *start == '.') continue;
        if (n == 2 && !memcmp(start,"..",2)) {
            while (used > 3 && result[used-1] != '\\') used--;
            result[used > 3 ? used-1 : 3] = 0;
            continue;
        }
        if (!valid_part(start,n) || used+1+n >= sizeof result) return false;
        if (used > 3) result[used++] = '\\';
        memcpy(result+used,start,n);
        result[used+n] = 0;
    }
    dos_decode(result,out);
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

static int add(fsx_list_t *l, const char *name, int attr, uint8_t *dta) {
    if (l->n == l->cap) {
        int cap = l->cap ? 2*l->cap : 32;
        fsx_entry_t *e = realloc(l->e,cap*sizeof *e);
        if (!e) return FR_MEMORY;
        l->cap = cap;
        l->e = e;
    }
    fsx_entry_t *e = &l->e[l->n++];
    memset(e,0,sizeof *e);
    dos_decode(name,e->name);
    e->width = strlen(name);
    e->attr = attr;
    if (dta) {
        memcpy(&e->time,dta+22,2);
        memcpy(&e->date,dta+24,2);
        memcpy(&e->size,dta+26,4);
    }
    return 0;
}

int fsx_list_read(fsx_list_t *l, const char *path, bool hidden) {
    fsx_list_free(l);
    if (!dos_encode(path,buf->path,sizeof buf->path-4)) return FR_INVALID_NAME;
    if (!fsx_is_root(path)) {
        if (add(l,"..",AM_DIR,NULL)) return FR_MEMORY;
        strcat(buf->path,"\\");
    }
    strcat(buf->path,"*.*");
    struct SREGS s;
    segread(&s);
    union REGS r = {0};
    r.h.ah = 0x2f;
    int386x(0x21,&r,&r,&s);
    uint16_t old_ds = s.es, old_dx = r.w.bx;
    r.h.ah = 0x1a;
    r.w.dx = OFF(dta);
    call(&r);
    r.w.ax = 0x4e00;
    r.w.cx = 0x37;
    r.w.dx = OFF(path);
    int err;
    for (;;) {
        err = call(&r);
        if (err) {
            if (err == 18 || err == 2) err = 0;
            break;
        }
        uint8_t attr = buf->dta[21];
        char *name = (char *)buf->dta+30;
        name[12] = 0;
        if (*name && !(attr & 8) && (hidden || !(attr & 6)) && strcmp(name,".") && strcmp(name,"..")) {
            err = add(l,name,attr,buf->dta);
            if (err) break;
        }
        dos_yield();
        r.w.ax = 0x4f00;
    }
    segread(&s);
    s.ds = old_ds;
    r.h.ah = 0x1a;
    r.w.dx = old_dx;
    int386x(0x21,&r,&r,&s);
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
        case FR_INVALID_NAME: return "Invalid DOS 8.3 path or destination";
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

static int install(const char *src, const char *dst, bool replace) {
    if (!replace) return rename_path(src,dst);
    char backup[FSX_PATH];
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
    int32_t size = filelength(in);
    if (size < 0) { close(in); return 1; }
    err = sibling(dst,tmp,"TMP",&out);
    if (err) { close(in); return err; }
    uint8_t *data = malloc(16384);
    if (!data) err = FR_MEMORY;
    int32_t done = 0;
    while (!err) {
        if (!op->progress(op->ctx,src,done,size)) { err = CANCELLED; break; }
        if (done == size) break;
        int chunk = size-done > 16384 ? 16384 : size-done;
        if (read(in,data,chunk) != chunk) { err = 1; break; }
        if (write(out,data,chunk) != chunk) { err = 112; break; }
        done += chunk;
    }
    free(data);
    union REGS r = {0};
    r.w.ax = 0x5700;
    r.w.bx = in;
    if (!err && !call(&r)) {
        r.w.ax = 0x5701;
        r.w.bx = out;
        call(&r);
    }
    close(in);
    if (close(out) && !err) err = 112;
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
