/* frank-dev: <stdio.h>. The console is the screen (UTF-8 out, a keyboard line
 * in); files are on the card: "/dir/file.txt", "C:\dir\file.txt", or relative
 * to the directory the program was started in. At most 8 files open. */
#ifndef _STDIO_H
#define _STDIO_H
#include <stddef.h>
#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct __fk_file FILE;
typedef long fpos_t;
extern FILE *__fk_stdin, *__fk_stdout, *__fk_stderr;
#define stdin __fk_stdin
#define stdout __fk_stdout
#define stderr __fk_stderr
#define EOF (-1)
#define BUFSIZ 512
#define FILENAME_MAX 256
#define FOPEN_MAX 8
/* the message, then the card's error (the C library sets few errno values) */
#define perror(s) fprintf(__fk_stderr, "%s%san error\n", (s) ? (s) : "", (s) ? ": " : "")
/* not in the firmware (a program that uses them has its own) */
FILE *tmpfile(void);
FILE *freopen(const char *path, const char *mode, FILE *f);
/* the files' buffering is the C library's own */
#define setbuf(f, b) ((void)(f), (void)(b))
#define setvbuf(f, b, m, n) ((void)(f), (void)(b), 0)
#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2
/* off_t is long: the same as fseek and ftell */
#define fseeko fseek
#define ftello ftell
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

int printf(const char *fmt, ...);
int vprintf(const char *fmt, va_list ap);
int fprintf(FILE *f, const char *fmt, ...);
int vfprintf(FILE *f, const char *fmt, va_list ap);
int sprintf(char *s, const char *fmt, ...);
int snprintf(char *s, size_t n, const char *fmt, ...);
int vsprintf(char *s, const char *fmt, va_list ap);
int vsnprintf(char *s, size_t n, const char *fmt, va_list ap);
int sscanf(const char *s, const char *fmt, ...);
int vsscanf(const char *s, const char *fmt, va_list ap);
int puts(const char *s);
int putchar(int c);
int fputs(const char *s, FILE *f);
int fputc(int c, FILE *f);
int putc(int c, FILE *f);
int getchar(void);
int fgetc(FILE *f);
int getc(FILE *f);
int ungetc(int c, FILE *f);
char *fgets(char *s, int n, FILE *f);
FILE *fopen(const char *path, const char *mode);
int fclose(FILE *f);
size_t fread(void *p, size_t size, size_t n, FILE *f);
size_t fwrite(const void *p, size_t size, size_t n, FILE *f);
int fseek(FILE *f, long offset, int whence);
long ftell(FILE *f);
void rewind(FILE *f);
int feof(FILE *f);
int ferror(FILE *f);
int fflush(FILE *f);
int remove(const char *path);
int rename(const char *from, const char *to);
#ifdef __cplusplus
}
#endif
#endif
