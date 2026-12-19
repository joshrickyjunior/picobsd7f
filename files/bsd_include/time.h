/* time.h -- time functions for the BSD-ABI libc layer */
#ifndef _BSD_TIME_H
#define _BSD_TIME_H

#include <bsd_types.h>
#include <bsd_syscall.h>

struct timespec {
    long tv_sec;
    long tv_nsec;
};

struct tm {
    int tm_sec, tm_min, tm_hour;
    int tm_mday, tm_mon, tm_year;
    int tm_wday, tm_yday, tm_isdst;
    long tm_gmtoff;
    const char *tm_zone;
};

int clock_gettime(int clk, struct timespec *tp);
int nanosleep(const struct timespec *req, struct timespec *rem);
time_t time(time_t *tloc);
struct tm *localtime_r(const time_t *t, struct tm *tm);
struct tm *gmtime_r(const time_t *t, struct tm *tm);
size_t strftime(char *s, size_t max, const char *fmt, const struct tm *tm);

#endif
