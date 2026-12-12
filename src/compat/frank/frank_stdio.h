#ifndef MURM386_FRANK_STDIO_H
#define MURM386_FRANK_STDIO_H
#include <stddef.h>
#include <stdint.h>

/* These are internal firmware interfaces, not the Frank SDK stdio.h. */
uintptr_t frank_stdio_lookup(const char *name);
int frank_stdio_run(int (*body)(void *), void *opaque, const char *program);

#define FRANK_IO_CHUNK 4096u
#define FRANK_PATH_MAX 256u
/* Backend returns negative DOS error codes or a nonnegative result. */
int frank_fd_open(void *scratch, const char *path, int mode, int plus);
int frank_fd_close(int handle);
int frank_fd_commit(int handle);
long frank_fd_read(void *scratch, int handle, void *dst, size_t n);
long frank_fd_write(void *scratch, int handle, const void *src, size_t n);
long frank_fd_seek(int handle, long offset, int whence);
int frank_fd_remove(void *scratch, const char *path);
int frank_fd_rename(void *scratch, const char *from, const char *to);
#endif
