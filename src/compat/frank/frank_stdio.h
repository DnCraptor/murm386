#ifndef MURM386_FRANK_STDIO_H
#define MURM386_FRANK_STDIO_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* These are internal firmware interfaces, not the Frank SDK stdio.h. */
uintptr_t frank_stdio_lookup(const char *name);
int frank_stdio_run(int (*body)(void *), void *opaque, const char *program);

#define FRANK_IO_CHUNK 4096u
#define FRANK_PATH_MAX 256u
/* Backend returns negative DOS error codes or a nonnegative result. */
int frank_fd_open(void *scratch, const char *path, int mode, int plus);
/* PicoMite service flags: read=1, write=2, create/truncate=4, append=8.
 * Unlike fopen("r+"), write-only existing and read/write create are distinct. */
int frank_fd_open_app(void *scratch, const char *path, unsigned mode);
int frank_fd_close(int handle);
int frank_fd_commit(int handle);
long frank_fd_read(void *scratch, int handle, void *dst, size_t n);
long frank_fd_write(void *scratch, int handle, const void *src, size_t n);
long frank_fd_seek(int handle, long offset, int whence);
int frank_fd_remove(void *scratch, const char *path);
int frank_fd_rename(void *scratch, const char *from, const char *to);
/* A DOS DTA is an opaque 43-byte continuation record. Each DIR owns one. */
#define FRANK_DTA_SIZE 43u
#define FRANK_ATTR_DIR 0x10u
typedef struct {
    uint32_t size;
    uint16_t date, time;
    uint8_t attr;
    char name[13];
} FrankFileInfo;
int frank_fd_resolve(void *scratch, const char *path, char out[FRANK_PATH_MAX]);
int frank_fd_stat(void *scratch, const char *path, FrankFileInfo *info);
int frank_fd_find(void *scratch, const char *dir, uint8_t state[FRANK_DTA_SIZE],
                  FrankFileInfo *info);
/* The name of what frank_fd_find() has just found as the disk has it, long or
 * with small letters. False, and out undefined: take the one in info. */
bool frank_fd_long_name(const uint8_t state[FRANK_DTA_SIZE], char *out, size_t capacity);
int frank_fd_mkdir(void *scratch, const char *path);
int frank_fd_rmdir(void *scratch, const char *path);
#endif
