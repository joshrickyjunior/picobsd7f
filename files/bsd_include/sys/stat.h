/* sys/stat.h -- file status and permission calls for the BSD-ABI libc layer */
#ifndef _BSD_SYS_STAT_H
#define _BSD_SYS_STAT_H

#include <bsd_types.h>

struct stat {
    dev_t st_dev;
    ino_t st_ino;
    mode_t st_mode;
    nlink_t st_nlink;
    uid_t st_uid;
    gid_t st_gid;
    dev_t st_rdev;
    off_t st_size;
    long st_atime;
    long st_mtime;
    long st_ctime;
    long st_blksize;
    long st_blocks;
};

#define S_IFMT   0170000
#define S_IFDIR  0040000
#define S_IFCHR  0020000
#define S_IFBLK  0060000
#define S_IFREG  0100000
#define S_IFIFO  0010000
#define S_IFLNK  0120000
#define S_IFSOCK 0140000
#define S_ISDIR(m)  (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m)  (((m) & S_IFMT) == S_IFREG)
#define S_ISCHR(m)  (((m) & S_IFMT) == S_IFCHR)

int mkdir(const char *path, int mode);
int chmod(const char *path, int mode);
int umask(int m);
int stat(const char *path, struct stat *st);
int fstat(int fd, struct stat *st);

#endif
