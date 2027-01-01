/* frank-dev — a struct stat as POSIX has it, for Perl: the board's (size,
 * mode, time) filled in and the rest made up (lang/common/posix/posix_frank.c);
 * "stat" is frank_stat in Perl's sources */
#ifndef FRANK_PERL_SYS_STAT_H
#define FRANK_PERL_SYS_STAT_H
#include_next <sys/stat.h>
#include <sys/types.h>
#include <time.h>
struct frank_stat {
    unsigned st_dev, st_ino;
    mode_t st_mode;
    unsigned st_nlink;
    uid_t st_uid;
    gid_t st_gid;
    unsigned st_rdev;
    off_t st_size;
    long st_blksize, st_blocks;
    time_t st_atime, st_mtime, st_ctime;
};
int frank_stat(const char *path, struct frank_stat *st);
int frank_fstat(int fd, struct frank_stat *st);
#define stat frank_stat
#define fstat frank_fstat
#define lstat frank_stat
#undef chmod
int chmod(const char *path, mode_t mode);
mode_t umask(mode_t m);
#define S_IFCHR 0020000
#define S_IFBLK 0060000
#define S_IFIFO 0010000
#define S_IFLNK 0120000
#define S_IFSOCK 0140000
#define S_ISCHR(m) (((m) & S_IFMT) == S_IFCHR)
#define S_ISBLK(m) (((m) & S_IFMT) == S_IFBLK)
#define S_ISFIFO(m) (((m) & S_IFMT) == S_IFIFO)
#define S_ISLNK(m) (((m) & S_IFMT) == S_IFLNK)
#define S_ISSOCK(m) (((m) & S_IFMT) == S_IFSOCK)
#define S_ISUID 04000
#define S_ISGID 02000
#define S_ISVTX 01000
#define S_IXUSR 0100
#define S_IRWXG 0070
#define S_IRGRP 0040
#define S_IWGRP 0020
#define S_IXGRP 0010
#define S_IRWXO 0007
#define S_IROTH 0004
#define S_IWOTH 0002
#define S_IXOTH 0001
#endif
