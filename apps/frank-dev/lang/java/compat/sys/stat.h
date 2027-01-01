/* frank-dev — a struct stat as POSIX has it for miniJVM: the board's (src/cc/include/sys/stat.h:
 * size, mode, time) is filled and copied (posix_frank.c); "stat" is frank_stat in these sources */
#ifndef FRANK_COMPAT_SYS_STAT_H
#define FRANK_COMPAT_SYS_STAT_H
#include_next <sys/stat.h>
#include <sys/types.h>
#include <time.h>
struct frank_stat {
    dev_t st_dev;
    ino_t st_ino;
    mode_t st_mode;
    nlink_t st_nlink;
    uid_t st_uid;
    gid_t st_gid;
    dev_t st_rdev;
    long st_size;
    long st_blksize, st_blocks;
    time_t st_atime, st_mtime, st_ctime;
};
int frank_stat(const char *path, struct frank_stat *st);
int frank_fstat(int fd, struct frank_stat *st);
#define stat frank_stat
#define fstat frank_fstat
#define lstat frank_stat
#define S_IFLNK 0120000
#define S_ISLNK(m) (((m) & S_IFMT) == S_IFLNK)
#define S_IRWXG 0070
#define S_IRGRP 0040
#define S_IWGRP 0020
#define S_IXGRP 0010
#define S_IRWXO 0007
#define S_IROTH 0004
#define S_IWOTH 0002
#define S_IXOTH 0001
#define S_IXUSR 0100
#endif
