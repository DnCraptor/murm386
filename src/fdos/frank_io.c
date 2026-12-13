/* Frank libc backend: reuse FDOS handles and guest-memory I/O. */
#include <pico.h>
#include "hdrs.h"
#include "../mem.h"
#include "../compat/frank/frank_stdio.h"
#include "../compat/frank/frank_text.h"
#include "kernel_guest_proxy.h"
#if defined(PICO_RP2350) && PICO_RP2350
extern uint32_t arm_native_dos_guest_linear(const void *ptr);
/* These two adapters live beside FDOS's private path resolver and SDA. */
extern int frank_dos_resolve(dos_far_ptr path, char *out, size_t capacity);
extern int frank_dos_find(dos_far_ptr dta, dos_far_ptr pattern, int first);
_Static_assert(sizeof(dmatch) == FRANK_DTA_SIZE, "Frank DTA size");
_Static_assert(sizeof(((dmatch *)0)->dm_name) == sizeof(((FrankFileInfo *)0)->name),
               "Frank short name size");

static dos_far_ptr scratch_far(void *scratch, unsigned off)
{
    uint32_t linear = arm_native_dos_guest_linear(scratch) + off;
    return MK_FP(linear >> 4, linear & 15u);
}

static int stage_path(void *scratch, unsigned off, const char *path)
{
    char buf[FRANK_PATH_MAX];
    size_t i;
    if (!path || !*path)
        return DE_PATHNOTFND;
    for (i = 0; i < sizeof buf; ++i) {
        char c = path[i];
        /* No DOS wildcard expansion in a C library file operation. */
        if (c == '*' || c == '?')
            return DE_INVLDPARM;
        buf[i] = c == '/' ? '\\' : c;
        if (!c) {
            guest_write_block(arm_native_dos_guest_linear(scratch) + off,
                              buf, i + 1);
            return SUCCESS;
        }
    }
    return DE_PATHNOTFND;
}

int frank_fd_open(void *scratch, const char *path, int mode, int plus)
{
    int rc = stage_path(scratch, 0, path);
    if (rc < 0) return rc;
    unsigned flags = plus ? O_RDWR : (mode == 'r' ? O_RDONLY : O_WRONLY);
    flags |= O_NOINHERIT;
    flags |= mode == 'r' ? O_OPEN : mode == 'w' ? O_CREAT | O_TRUNC : O_CREAT | O_OPEN;
    long result = DosLfnOpen(scratch_far(scratch, 0), flags, 0);
    /* Extended DOS open returns action in the high word, handle in low. */
    return result < 0 ? (int)result : (int)(result & 0xffffu);
}
int frank_fd_open_app(void *scratch, const char *path, unsigned mode)
{
    if ((mode & ~15u) || !(mode & 3u) || ((mode & 12u) && !(mode & 2u)))
        return DE_INVLDPARM;
    int rc = stage_path(scratch, 0, path);
    if (rc < 0) return rc;
    unsigned flags = (mode & 3u) == 3u ? O_RDWR :
                     (mode & 2u) ? O_WRONLY : O_RDONLY;
    flags |= O_NOINHERIT;
    flags |= (mode & 8u) ? O_CREAT | O_OPEN :
             (mode & 4u) ? O_CREAT | O_TRUNC : O_OPEN;
    long result = DosLfnOpen(scratch_far(scratch, 0), flags, 0);
    return result < 0 ? (int)result : (int)(result & 0xffffu);
}
/* Do not redirect ordinary files, NUL, AUX, or raw devices into VRAM.
 * Require the standard cooked console device and a valid SFT. */
bool frank_fd_is_console(int handle)
{
    if (handle != 1 && handle != 2) return false;
    int idx = get_sft_idx((UCOUNT)handle);
    if (idx < 0) return false;
    dos_far_ptr p = idx_to_sft(idx);
    if (far_is_null(p) || far_is_end(p)) return false;
    UWORD flags = fdos_sft_flags_raw(p);
    return (flags & (SFT_FDEVICE | SFT_FCONOUT | SFT_FBINARY | SFT_FSHARED)) ==
           (SFT_FDEVICE | SFT_FCONOUT) &&
           EFFECTIVE(fdos_sft_dev_raw(p)) == EFFECTIVE(fdos_lol_syscon());
}
unsigned frank_fd_text_codepage(void)
{
    UWORD active, system;
    return DosGetCodepage(&active, &system) == SUCCESS ? active : 437u;
}
void frank_fd_text_column(unsigned col)
{
    update_scr_pos('\r', 1);
    update_scr_pos(' ', (unsigned char)col);
}
void frank_fd_text_service(int handle)
{
    if (!frank_fd_is_console(handle)) return;
    int idx = get_sft_idx((UCOUNT)handle);
    dos_far_ptr dev = sft_to_dev(idx_to_sft(idx));
    if (check_handle_break(&dev) == 0x13 && !terminate_requested())
        (void)read_char(idx, -1, TRUE);
}
int frank_fd_close(int handle) { return DosClose(handle); }
int frank_fd_commit(int handle) { return DosCommit(handle); }

long frank_fd_read(void *scratch, int handle, void *dst, size_t n)
{
    if (n > FRANK_IO_CHUNK) return DE_INVLDPARM;
    long rc = DosRead(handle, n, scratch_far(scratch, 0));
    if (rc > 0 && (size_t)rc <= n)
        guest_read_block(arm_native_dos_guest_linear(scratch), dst, (size_t)rc);
    return rc > (long)n ? DE_INVLDDATA : rc;
}
long frank_fd_write(void *scratch, int handle, const void *src, size_t n)
{
    if (n > FRANK_IO_CHUNK) return DE_INVLDPARM;
    guest_write_block(arm_native_dos_guest_linear(scratch), src, n);
    return DosWrite(handle, n, scratch_far(scratch, 0));
}
long frank_fd_seek(int handle, long offset, int whence)
{
    int rc;
    ULONG old = DosSeek(handle, 0, SEEK_CUR, &rc);
    if (rc < 0) return rc;
    ULONG base = 0;
    if (whence == SEEK_CUR) base = old;
    else if (whence == SEEK_END) {
        base = DosSeek(handle, 0, SEEK_END, &rc);
        if (rc < 0) return rc;
    } else if (whence != SEEK_SET) return DE_INVLDPARM;
    int64_t target = (int64_t)base + offset;
    if (target < 0 || target > INT32_MAX) {
        (void)DosSeek(handle, (LONG)old, SEEK_SET, &rc);
        return DE_SEEK;
    }
    ULONG result = DosSeek(handle, (LONG)target, SEEK_SET, &rc);
    return rc < 0 ? rc : (long)result;
}
int frank_fd_remove(void *scratch, const char *path)
{
    int rc = stage_path(scratch, 0, path);
    if (rc < 0) return rc;
    int attr = DosLfnGetFattr(scratch_far(scratch, 0));
    if (attr < 0) return attr;
    if (attr & D_DIR) return frank_fd_rmdir(scratch, path);
    return DosLfnDelete(scratch_far(scratch, 0));
}
int frank_fd_rename(void *scratch, const char *from, const char *to)
{
    int rc = stage_path(scratch, 0, from);
    if (rc < 0) return rc;
    rc = stage_path(scratch, FRANK_PATH_MAX, to);
    if (rc < 0) return rc;
    /* The FDOS long-filename backend has open/delete but no LFN rename. */
    return DosRename(scratch_far(scratch, 0), scratch_far(scratch, FRANK_PATH_MAX));
}

/* Resolve existing LFN components to DOS's canonical short path. This is
 * metadata lookup, not an open: read-only files and directories work too. */
int frank_fd_resolve(void *scratch, const char *path, char out[FRANK_PATH_MAX])
{
    int rc = stage_path(scratch, 0, path);
    if (rc < 0) return rc;
    return frank_dos_resolve(scratch_far(scratch, 0), out, FRANK_PATH_MAX);
}

/* Keep search state in the caller's record and restore the DOS DTA on every
 * call. Only the internally generated directory pattern may contain '*'. */
static int find_entry(void *scratch, const char *pattern,
                      uint8_t state[FRANK_DTA_SIZE], FrankFileInfo *info)
{
    const unsigned dta_off = FRANK_PATH_MAX;
    uint32_t linear = arm_native_dos_guest_linear(scratch);
    if (pattern) {
        size_t n = strlen(pattern) + 1;
        if (n > FRANK_PATH_MAX) return DE_PATHNOTFND;
        guest_write_block(linear, pattern, n);
    } else {
        guest_write_block(linear + dta_off, state, FRANK_DTA_SIZE);
    }
    int rc = frank_dos_find(scratch_far(scratch, dta_off),
                            scratch_far(scratch, 0), pattern != NULL);
    if (rc < 0) return rc;
    guest_read_block(linear + dta_off, state, FRANK_DTA_SIZE);
    const dmatch_handle dm = dmatch_guest(scratch_far(scratch, dta_off));
    info->attr = DM_GET8(dm, dm_attr_fnd);
    info->date = DM_GET16(dm, dm_date);
    info->time = DM_GET16(dm, dm_time);
    info->size = DM_GET32(dm, dm_size);
    guest_read_block(linear + dta_off + offsetof(dmatch, dm_name),
                     info->name, sizeof info->name);
    info->name[sizeof info->name - 1] = 0;
    return SUCCESS;
}

int frank_fd_stat(void *scratch, const char *path, FrankFileInfo *info)
{
    char canon[FRANK_PATH_MAX];
    int attr = frank_fd_resolve(scratch, path, canon);
    if (attr < 0) return attr;
    if (strlen(canon) == 3 && canon[1] == ':' && canon[2] == '\\') {
        memset(info, 0, sizeof *info);
        info->attr = D_DIR;
        return SUCCESS;
    }
    uint8_t state[FRANK_DTA_SIZE];
    return find_entry(scratch, canon, state, info);
}

int frank_fd_find(void *scratch, const char *dir, uint8_t state[FRANK_DTA_SIZE],
                  FrankFileInfo *info)
{
    if (!dir) return find_entry(scratch, NULL, state, info);
    char pattern[FRANK_PATH_MAX];
    size_t n = strlen(dir);
    if (!n || n + 5 > sizeof pattern) return DE_PATHNOTFND;
    memcpy(pattern, dir, n);
    if (pattern[n - 1] != '\\') pattern[n++] = '\\';
    memcpy(pattern + n, "*.*", 4);
    return find_entry(scratch, pattern, state, info);
}

/* FDOS currently creates directories via its 8.3 service. Resolve the
 * parent (possibly LFN), reject a non-8.3 leaf instead of truncating it. */
static bool short_leaf(const char *s)
{
    unsigned base = 0, ext = 0;
    bool dot = false;
    for (; *s; ++s) {
        unsigned char c = (unsigned char)*s;
        if (c == '.' && !dot && base) { dot = true; continue; }
        if (c <= ' ' || c >= 127 || strchr("\"*+,/:;<=>?[\\]|.", c)) return false;
        if (dot) { if (++ext > 3) return false; }
        else if (++base > 8) return false;
    }
    return base && (!dot || ext);
}
int frank_fd_mkdir(void *scratch, const char *path)
{
    char parent[FRANK_PATH_MAX], canon[FRANK_PATH_MAX];
    size_t n = strlen(path);
    if (!n || n >= sizeof parent) return DE_PATHNOTFND;
    memcpy(parent, path, n + 1);
    while (n > 1 && (parent[n-1] == '\\' || parent[n-1] == '/')) parent[--n] = 0;
    size_t cut = n;
    while (cut && parent[cut-1] != '/' && parent[cut-1] != '\\' && parent[cut-1] != ':') --cut;
    const char *leaf = path + cut;
    char name[13];
    if (n - cut >= sizeof name) return DE_INVLDPARM;
    memcpy(name, leaf, n - cut); name[n - cut] = 0;
    if (!short_leaf(name)) return DE_INVLDPARM;
    if (cut) parent[cut] = 0; else strcpy(parent, ".");
    int rc = frank_fd_resolve(scratch, parent, canon);
    if (rc < 0) return rc;
    if (!(rc & D_DIR)) return DE_PATHNOTFND;
    n = strlen(canon);
    if (!n || n + 1 + strlen(name) >= sizeof canon) return DE_PATHNOTFND;
    if (canon[n-1] != '\\') canon[n++] = '\\';
    strcpy(canon+n, name);
    rc = stage_path(scratch, 0, canon);
    return rc < 0 ? rc : DosMkRmdir(scratch_far(scratch, 0), 0x39);
}
int frank_fd_rmdir(void *scratch, const char *path)
{
    char canon[FRANK_PATH_MAX];
    int rc = frank_fd_resolve(scratch, path, canon);
    if (rc < 0) return rc;
    if (!(rc & D_DIR) || strlen(canon) <= 3) return DE_ACCESS;
    rc = stage_path(scratch, 0, canon);
    return rc < 0 ? rc : DosMkRmdir(scratch_far(scratch, 0), 0x3a);
}
#endif
