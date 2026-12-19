/* fcntl.h -- open flags and fcntl for the BSD-ABI libc layer */
#ifndef _BSD_FCNTL_H
#define _BSD_FCNTL_H

#include <bsd_syscall.h>

#define F_DUPFD 0
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4

int open(const char *path, int flags, ...);
int fcntl(int fd, int cmd, ...);

#endif
