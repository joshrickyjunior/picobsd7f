/* sys/ioctl.h -- ioctl and PTY/TTY ioctls for the BSD-ABI libc layer */
#ifndef _BSD_SYS_IOCTL_H
#define _BSD_SYS_IOCTL_H

#include <bsd_types.h>
#include <bsd_syscall.h>

int ioctl(int fd, unsigned long request, ...);

struct winsize {
    unsigned short ws_row, ws_col, ws_xpixel, ws_ypixel;
};

/* Linux encodings, the ones the kernel accepts */
#define TIOCSCTTY   0x540E
#define TIOCSWINSZ  0x5414
#define TIOCGWINSZ  0x5413
#define TIOCGPGRP   0x540F
#define TIOCSPGRP   0x5410

#define _IOC_NRSHIFT   0
#define _IOC_TYPESHIFT 8
#define _IOC_SIZESHIFT 16
#define _IOC_DIRSHIFT  30
#define _IOC_NONE  0
#define _IOC_WRITE 1
#define _IOC_READ  2
#define _IOC(dir, type, nr, size) \
    (((unsigned long)(dir) << 30) | ((unsigned long)(size) << 16) | \
     ((unsigned long)(type) << 8) | (unsigned long)(nr))
#define _IO(type, nr)        _IOC(_IOC_NONE, type, nr, 0)
#define _IOR(type, nr, size) _IOC(_IOC_READ, type, nr, sizeof(size))
#define _IOW(type, nr, size) _IOC(_IOC_WRITE, type, nr, sizeof(size))
#define _IOWR(type, nr, size) _IOC(_IOC_READ | _IOC_WRITE, type, nr, sizeof(size))

#endif
