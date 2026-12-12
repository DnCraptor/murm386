/* Frank libc backend: reuse FDOS handles and guest-memory I/O. */
#include <pico.h>
#include "hdrs.h"
#include "../mem.h"
#include "../compat/frank/frank_stdio.h"
#if defined(PICO_RP2350) && PICO_RP2350
extern uint32_t arm_native_dos_guest_linear(const void *ptr);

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
    if (attr & D_DIR) return DE_ACCESS;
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
#endif
