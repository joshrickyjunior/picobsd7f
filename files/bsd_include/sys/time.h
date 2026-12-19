/* sys/time.h -- timeval and gettimeofday for the BSD-ABI libc layer */
#ifndef _BSD_SYS_TIME_H
#define _BSD_SYS_TIME_H

#include <bsd_types.h>

#ifndef _BSD_TIMEVAL_DEFINED
#define _BSD_TIMEVAL_DEFINED
struct timeval {
    long tv_sec;
    long tv_usec;
};
#endif

int gettimeofday(struct timeval *tv, void *tz);

#endif
