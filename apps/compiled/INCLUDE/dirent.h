/* frank-dev: <dirent.h>, the card's directories (four open at once; they
 * close when the program ends) */
#ifndef _DIRENT_H
#define _DIRENT_H
#ifdef __cplusplus
extern "C" {
#endif
typedef struct __fk_dir DIR;
struct dirent {
    char d_name[256];       /* UTF-8 */
    unsigned char d_type;   /* DT_DIR or DT_REG */
    long d_size;            /* bytes (frank-dev's own, not POSIX) */
};
#define DT_DIR 4
#define DT_REG 8
DIR *opendir(const char *path);
struct dirent *readdir(DIR *d);   /* NULL at the end */
int closedir(DIR *d);
#ifdef __cplusplus
}
#endif
#endif
