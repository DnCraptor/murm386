/* frank-dev: <unistd.h>, a little of it */
#ifndef _UNISTD_H
#define _UNISTD_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
int unlink(const char *path);      /* remove() */
int rmdir(const char *path);
int access(const char *path, int mode);   /* 0 when it exists */
#define F_OK 0
#define R_OK 4
#define W_OK 2
#define X_OK 1
unsigned sleep(unsigned seconds);
int chdir(const char *path);        /* the program's own, for relative names */
char *getcwd(char *buf, size_t n);
int isatty(int fd);                 /* 0, 1 and 2: the keyboard and the screen */
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
int usleep(unsigned long us);
#ifdef __cplusplus
}
#endif
#endif
