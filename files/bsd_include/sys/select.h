/* sys/select.h -- select() for the BSD-ABI libc layer */
#ifndef _BSD_SYS_SELECT_H
#define _BSD_SYS_SELECT_H

#include <bsd_types.h>
#include <sys/time.h>

#define FD_SETSIZE 64

typedef struct {
    unsigned char __bits[8];
} fd_set;

#define FD_ZERO(s) do { int __i; for (__i = 0; __i < 8; __i++) (s)->__bits[__i] = 0; } while (0)
#define FD_SET(fd, s) ((s)->__bits[(fd) >> 3] |= (unsigned char)(1u << ((fd) & 7)))
#define FD_CLR(fd, s) ((s)->__bits[(fd) >> 3] &= (unsigned char)~(1u << ((fd) & 7)))
#define FD_ISSET(fd, s) (((s)->__bits[(fd) >> 3] >> ((fd) & 7)) & 1)

int select(int nfds, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv);

#endif
