/*
 * bsd_crt.c -- start of the BSD-ABI C library layer for xmicro.
 *
 * Contains:
 *   - __bsd_syscall6(): the only place that issues the "syscall" instruction.
 *     It turns the FreeBSD carry-flag error return into -1 + errno.
 *   - _start: reads argc/argv/envp from the initial stack and calls main().
 *   - basic POSIX wrappers with FreeBSD numbers and FreeBSD errno values.
 *
 * Build together with bsd_hello.c:
 *   cc -nostdlib -static -no-pie -fno-stack-protector -fno-builtin -O2 \
 *      bsd_crt.c bsd_hello.c -o bsd_hello
 */
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include "bsd_syscall.h"

int errno;
char **environ;

typedef long ssize_t;
typedef long time_t;
typedef int pid_t;
typedef unsigned int useconds_t;

/* forward declarations used before their definitions */
void *malloc(size_t n);
void free(void *p);
void *memset(void *s, int c, size_t n);
void *memcpy(void *dst, const void *src, size_t n);
size_t strlen(const char *s);
int strncmp(const char *a, const char *b, size_t n);
char *strchr(const char *s, int c);
int snprintf(char *buf, size_t cap, const char *fmt, ...);
const char *strerror(int e);
typedef unsigned long size_t;

/* the single raw system-call entry point: returns -1 and sets errno on error */
long __bsd_syscall6(long n, long a1, long a2, long a3, long a4, long a5, long a6)
{
    long ret;
    unsigned char cf;
    register long r10 __asm__("r10") = a4;
    register long r8  __asm__("r8")  = a5;
    register long r9  __asm__("r9")  = a6;
    __asm__ volatile(
        "syscall\n"
        "setc %1\n"
        : "=a"(ret), "=qm"(cf)
        : "a"(n), "D"(a1), "S"(a2), "d"(a3), "r"(r10), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory");
    if (cf) {
        errno = (int)ret;
        return -1;
    }
    return ret;
}

#define SC0(n)                 __bsd_syscall6(n,0,0,0,0,0,0)
#define SC1(n,a)               __bsd_syscall6(n,(long)(a),0,0,0,0,0)
#define SC2(n,a,b)             __bsd_syscall6(n,(long)(a),(long)(b),0,0,0,0)
#define SC3(n,a,b,c)           __bsd_syscall6(n,(long)(a),(long)(b),(long)(c),0,0,0)
#define SC4(n,a,b,c,d)         __bsd_syscall6(n,(long)(a),(long)(b),(long)(c),(long)(d),0,0)
#define SC5(n,a,b,c,d,e)       __bsd_syscall6(n,(long)(a),(long)(b),(long)(c),(long)(d),(long)(e),0)
#define SC6(n,a,b,c,d,e,f)     __bsd_syscall6(n,(long)(a),(long)(b),(long)(c),(long)(d),(long)(e),(long)(f))

/* ---- basic I/O ---- */
ssize_t read(int fd, void *buf, size_t n)          { return SC3(SYS_read, fd, buf, n); }
ssize_t write(int fd, const void *buf, size_t n)   { return SC3(SYS_write, fd, buf, n); }
int open(const char *path, int flags, ...)
{
    int mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    return (int)SC3(SYS_open, path, flags, mode);
}
int close(int fd)                                  { return (int)SC1(SYS_close, fd); }
long lseek(int fd, long off, int whence)           { return SC3(SYS_lseek, fd, off, whence); }
int ioctl(int fd, unsigned long req, ...)
{
    unsigned long arg = 0;
    va_list ap;
    va_start(ap, req);
    arg = va_arg(ap, unsigned long);
    va_end(ap);
    return (int)SC3(SYS_ioctl, fd, req, arg);
}
int access(const char *path, int mode)             { return (int)SC2(SYS_access, path, mode); }

/* ---- process ---- */
int fork(void)                                     { return (int)SC0(SYS_fork); }
int execve(const char *path, char *const argv[], char *const envp[])
                                                   { return (int)SC3(SYS_execve, path, argv, envp); }
int wait4(int pid, int *status, int options, void *rusage)
                                                   { return (int)SC4(SYS_wait4, pid, status, options, rusage); }
int waitpid(int pid, int *status, int options)     { return (int)SC4(SYS_wait4, pid, status, options, 0); }
int wait(int *status)                              { return (int)SC4(SYS_wait4, -1, status, 0, 0); }
int getpid(void)                                   { return (int)SC0(SYS_getpid); }
int getppid(void)                                  { return (int)SC0(SYS_getppid); }
int getuid(void)                                   { return (int)SC0(SYS_getuid); }
int geteuid(void)                                  { return (int)SC0(SYS_geteuid); }
int getgid(void)                                   { return (int)SC0(SYS_getgid); }
int getegid(void)                                  { return (int)SC0(SYS_getegid); }
int kill(int pid, int sig)                         { return (int)SC2(SYS_kill, pid, sig); }
int setpgid(int pid, int pgid)                     { return (int)SC2(SYS_setpgid, pid, pgid); }
int setsid(void)                                   { return (int)SC0(SYS_setsid); }
int dup(int fd)                                    { return (int)SC1(SYS_dup, fd); }
int dup2(int oldfd, int newfd)                     { return (int)SC2(SYS_dup2, oldfd, newfd); }
int fcntl(int fd, int cmd, ...)
{
    long arg = 0;
    va_list ap;
    va_start(ap, cmd);
    arg = va_arg(ap, int);
    va_end(ap);
    return (int)SC3(SYS_fcntl, fd, cmd, arg);
}
int chdir(const char *path)                        { return (int)SC1(SYS_chdir, path); }
int mkdir(const char *path, int mode)              { return (int)SC2(SYS_mkdir, path, mode); }
int unlink(const char *path)                       { return (int)SC1(SYS_unlink, path); }
int chmod(const char *path, int mode)              { return (int)SC2(SYS_chmod, path, mode); }
int umask(int m)                                   { return (int)SC1(SYS_umask, m); }

void _exit(int code)                               { SC1(SYS_exit, code); for (;;) {} }
void exit(int code)                                { _exit(code); }

/* exec with a NULL-terminated argument list */
int execl(const char *path, const char *arg, ...)
{
    char *argv[64];
    va_list ap;
    int n = 0;

    argv[n++] = (char *)arg;
    va_start(ap, arg);
    while (n < 63) {
        char *a = va_arg(ap, char *);
        argv[n++] = a;
        if (!a) break;
    }
    va_end(ap);
    argv[63] = NULL;
    return execve(path, argv, environ);
}

/* ---- memory ---- */
void *brk(void *addr)                              { return (void *)SC1(SYS_break, addr); }
void *mmap(void *addr, size_t len, int prot, int flags, int fd, long off)
                                                   { return (void *)SC6(SYS_mmap, addr, len, prot, flags, fd, off); }
int munmap(void *addr, size_t len)                 { return (int)SC2(SYS_munmap, addr, len); }
int mprotect(void *addr, size_t len, int prot)     { return (int)SC3(SYS_mprotect, addr, len, prot); }

/* ---- environment ---- */
char *getenv(const char *name)
{
    size_t n;
    char **e;

    if (!name || !*name) return NULL;
    n = strlen(name);
    for (e = environ; e && *e; e++) {
        if (strncmp(*e, name, n) == 0 && (*e)[n] == '=')
            return *e + n + 1;
    }
    return NULL;
}

int setenv(const char *name, const char *value, int overwrite)
{
    size_t n, vlen, i, count = 0;
    char *entry;
    char **e, **ne;

    if (!name || !*name || strchr(name, '=') || !value) { errno = EINVAL; return -1; }
    n = strlen(name);
    vlen = strlen(value);
    for (e = environ; e && *e; e++) {
        if (strncmp(*e, name, n) == 0 && (*e)[n] == '=') {
            if (!overwrite) return 0;
            entry = (char *)malloc(n + 1 + vlen + 1);
            if (!entry) { errno = ENOMEM; return -1; }
            memcpy(entry, name, n);
            entry[n] = '=';
            memcpy(entry + n + 1, value, vlen + 1);
            *e = entry;
            return 0;
        }
    }
    entry = (char *)malloc(n + 1 + vlen + 1);
    if (!entry) { errno = ENOMEM; return -1; }
    memcpy(entry, name, n);
    entry[n] = '=';
    memcpy(entry + n + 1, value, vlen + 1);
    for (e = environ; e && *e; e++) count++;
    ne = (char **)malloc((count + 2) * sizeof(char *));
    if (!ne) { free(entry); errno = ENOMEM; return -1; }
    for (i = 0; i < count; i++) ne[i] = environ[i];
    ne[count] = entry;
    ne[count + 1] = NULL;
    environ = ne;
    return 0;
}

/* ---- time ---- */
struct timespec { long tv_sec; long tv_nsec; };
struct timeval { long tv_sec; long tv_usec; };
struct tm {
    int tm_sec, tm_min, tm_hour;
    int tm_mday, tm_mon, tm_year;
    int tm_wday, tm_yday, tm_isdst;
    long tm_gmtoff;
    const char *tm_zone;
};

int clock_gettime(int clk, struct timespec *tp)    { return (int)SC2(SYS_clock_gettime, clk, tp); }
int nanosleep(const struct timespec *req, struct timespec *rem)
                                                   { return (int)SC2(SYS_nanosleep, req, rem); }
int gettimeofday(struct timeval *tv, void *tz)
{
    (void)tz;
    if (tv) return (int)SC2(SYS_gettimeofday, tv, 0);
    return (int)SC2(SYS_gettimeofday, 0, 0);
}
int usleep(useconds_t usec)
{
    struct timespec ts;
    ts.tv_sec = (long)(usec / 1000000u);
    ts.tv_nsec = (long)(usec % 1000000u) * 1000L;
    return nanosleep(&ts, NULL);
}
int sleep(unsigned int sec)
{
    struct timespec ts;
    ts.tv_sec = (long)sec;
    ts.tv_nsec = 0;
    return nanosleep(&ts, NULL);
}
time_t time(time_t *tloc)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) return -1;
    if (tloc) *tloc = ts.tv_sec;
    return ts.tv_sec;
}

/* civil date from days since 1970-01-01 (UTC; no timezone database) */
static void time_to_tm(time_t t, struct tm *tm)
{
    long long days = t / 86400;
    long long rem = t % 86400;
    long long z, era, doe, yoe, y, doy, mp, d, m;

    if (rem < 0) { rem += 86400; days--; }
    tm->tm_hour = (int)(rem / 3600);
    tm->tm_min = (int)((rem % 3600) / 60);
    tm->tm_sec = (int)(rem % 60);
    z = days + 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    tm->tm_year = (int)(y - 1900);
    tm->tm_mon = (int)(m - 1);
    tm->tm_mday = (int)d;
    tm->tm_yday = (int)(days - (long long)((tm->tm_year + 1900) / 4 * 1461 / 4));
    {
        /* simpler day-of-year */
        static const int mdays[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
        int yy = (int)(y - 1900);
        int leap = (yy % 4 == 0 && (yy % 100 != 0 || yy % 400 == 0));
        tm->tm_yday = mdays[tm->tm_mon] + tm->tm_mday - 1 + (leap && tm->tm_mon > 1);
    }
    {
        long long wd = (days + 4) % 7;  /* 1970-01-01 was a Thursday */
        if (wd < 0) wd += 7;
        tm->tm_wday = (int)wd;
    }
    tm->tm_isdst = 0;
    tm->tm_gmtoff = 0;
    tm->tm_zone = "UTC";
}

struct tm *gmtime_r(const time_t *t, struct tm *tm)
{
    if (!t || !tm) return NULL;
    time_to_tm(*t, tm);
    return tm;
}

struct tm *localtime_r(const time_t *t, struct tm *tm)
{
    return gmtime_r(t, tm);   /* kernel clock is UTC */
}

static const char *const wday_short[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char *const wday_long[7]  = { "Sunday", "Monday", "Tuesday", "Wednesday",
                                           "Thursday", "Friday", "Saturday" };
static const char *const mon_short[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                           "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
static const char *const mon_long[12]  = { "January", "February", "March", "April", "May", "June",
                                           "July", "August", "September", "October", "November", "December" };

size_t strftime(char *s, size_t max, const char *fmt, const struct tm *tm)
{
    size_t n = 0;
    int yr;
    char tmp[32];

    if (!s || !fmt || !tm) return 0;
    for (; *fmt; fmt++) {
        int k = 0;
        if (*fmt != '%') { tmp[k++] = *fmt; }
        else {
            fmt++;
            switch (*fmt) {
            case 'Y': k = snprintf(tmp, sizeof tmp, "%d", tm->tm_year + 1900); break;
            case 'y': k = snprintf(tmp, sizeof tmp, "%02d", (tm->tm_year + 1900) % 100); break;
            case 'm': k = snprintf(tmp, sizeof tmp, "%02d", tm->tm_mon + 1); break;
            case 'd': k = snprintf(tmp, sizeof tmp, "%02d", tm->tm_mday); break;
            case 'e': k = snprintf(tmp, sizeof tmp, "%2d", tm->tm_mday); break;
            case 'H': k = snprintf(tmp, sizeof tmp, "%02d", tm->tm_hour); break;
            case 'I': yr = tm->tm_hour % 12; if (yr == 0) yr = 12;
                      k = snprintf(tmp, sizeof tmp, "%02d", yr); break;
            case 'M': k = snprintf(tmp, sizeof tmp, "%02d", tm->tm_min); break;
            case 'S': k = snprintf(tmp, sizeof tmp, "%02d", tm->tm_sec); break;
            case 'p': k = snprintf(tmp, sizeof tmp, "%s", tm->tm_hour < 12 ? "AM" : "PM"); break;
            case 'a': k = snprintf(tmp, sizeof tmp, "%s", wday_short[(tm->tm_wday % 7 + 7) % 7]); break;
            case 'A': k = snprintf(tmp, sizeof tmp, "%s", wday_long[(tm->tm_wday % 7 + 7) % 7]); break;
            case 'b': case 'h': k = snprintf(tmp, sizeof tmp, "%s", mon_short[(tm->tm_mon % 12 + 12) % 12]); break;
            case 'B': k = snprintf(tmp, sizeof tmp, "%s", mon_long[(tm->tm_mon % 12 + 12) % 12]); break;
            case 'j': k = snprintf(tmp, sizeof tmp, "%03d", tm->tm_yday + 1); break;
            case 'w': k = snprintf(tmp, sizeof tmp, "%d", tm->tm_wday); break;
            case 'u': k = snprintf(tmp, sizeof tmp, "%d", tm->tm_wday == 0 ? 7 : tm->tm_wday); break;
            case 'Z': k = snprintf(tmp, sizeof tmp, "%s", tm->tm_zone ? tm->tm_zone : "UTC"); break;
            case 'F': k = snprintf(tmp, sizeof tmp, "%04d-%02d-%02d",
                                   tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday); break;
            case 'T': case 'X': k = snprintf(tmp, sizeof tmp, "%02d:%02d:%02d",
                                   tm->tm_hour, tm->tm_min, tm->tm_sec); break;
            case 'R': k = snprintf(tmp, sizeof tmp, "%02d:%02d", tm->tm_hour, tm->tm_min); break;
            case '%': tmp[k++] = '%'; break;
            case 'n': tmp[k++] = '\n'; break;
            case 't': tmp[k++] = '\t'; break;
            case 0: tmp[k++] = '%'; break;
            default: tmp[k++] = '%'; tmp[k++] = *fmt; break;
            }
        }
        if (n + (size_t)k >= max) return 0;
        for (int i = 0; i < k; i++) s[n++] = tmp[i];
    }
    if (max == 0) return 0;
    s[n] = 0;
    return n;
}

/* ---- pseudo terminals ---- */
int posix_openpt(int flags)                        { return (int)SC1(SYS_posix_openpt, flags); }
int grantpt(int fd)                                { (void)fd; return 0; }
int unlockpt(int fd)
{
    int lock = 0;
    /* The kernel unlocks the master at creation; TIOCSPTLCK may be unknown. */
    if (ioctl(fd, TIOCSPTLCK, &lock) == 0 || errno == ENOTTY) return 0;
    return -1;
}
char *ptsname(int fd)
{
    static char name[64];
    int n;
    if (ioctl(fd, TIOCGPTN, &n) != 0) return NULL;
    snprintf(name, sizeof name, "/dev/pts/%d", n);
    return name;
}

/* ---- SysV shared memory ---- */
struct ipc_perm {
    unsigned int cuid, cgid, uid, gid;
    unsigned short mode, seq;
    int key;
};
struct shmid_ds {
    struct ipc_perm shm_perm;
    size_t shm_segsz;
    int shm_lpid, shm_cpid;
    unsigned int shm_nattch;
    long shm_atime, shm_dtime, shm_ctime;
};
#define SHM_MAX_IDS 64
static size_t shm_sizes[SHM_MAX_IDS];

int shmget(int key, size_t size, int shmflg)
{
    int id = (int)SC3(SYS_shmget, key, size, shmflg);
    if (id >= 0 && id < SHM_MAX_IDS)
        shm_sizes[id] = (size + 4095) & ~(size_t)4095;
    return id;
}
void *shmat(int shmid, const void *shmaddr, int shmflg)
{
    long r = SC3(SYS_shmat, shmid, shmaddr, shmflg);
    return (void *)r;
}
int shmdt(const void *shmaddr)                     { return (int)SC1(SYS_shmdt, shmaddr); }
int shmctl(int shmid, int cmd, struct shmid_ds *buf)
{
    if (cmd == IPC_STAT && buf) {
        int id = shmid >= 0 ? shmid : 0;
        memset(buf, 0, sizeof *buf);
        if (id < SHM_MAX_IDS) buf->shm_segsz = shm_sizes[id];
        /* the kernel returns 0 and does not fill the buffer */
        (void)SC3(SYS_shmctl, shmid, cmd, buf);
        return 0;
    }
    return (int)SC3(SYS_shmctl, shmid, cmd, buf);
}

/* ---- signals ---- */
int sigaction(int sig, const void *act, void *oact) { return (int)SC3(SYS_sigaction, sig, act, oact); }
int sigprocmask(int how, const void *set, void *oset)
                                                   { return (int)SC3(SYS_sigprocmask, how, set, oset); }

/* ---- heap: one anonymous mapping per block, with a 16-byte header ---- */
struct alloc_hdr {
    size_t size;    /* usable bytes in this block */
    size_t pad;     /* keeps the payload 16-byte aligned */
};
#define HEAP_MAGIC 0x4d414c4c4f430001UL
#ifndef MAP_PRIVATE
#define MAP_PRIVATE 0x0002
#endif
#ifndef PROT_READ
#define PROT_READ  1
#define PROT_WRITE 2
#endif

void *malloc(size_t n)
{
    size_t total;
    struct alloc_hdr *h;

    if (n == 0) n = 1;
    if (n > (size_t)-1 - sizeof(struct alloc_hdr) - 4096)
        return NULL;
    total = sizeof(struct alloc_hdr) + n;
    total = (total + 4095) & ~(size_t)4095;
    h = (struct alloc_hdr *)mmap(NULL, total, PROT_READ | PROT_WRITE,
                                 MAP_ANON | MAP_PRIVATE, -1, 0);
    if ((long)h < 0 && (long)h > -4096) {
        errno = ENOMEM;
        return NULL;
    }
    h->size = n;
    h->pad = HEAP_MAGIC;
    return (void *)(h + 1);
}

void free(void *p)
{
    struct alloc_hdr *h;

    if (!p) return;
    h = ((struct alloc_hdr *)p) - 1;
    if (h->pad != HEAP_MAGIC) return;  /* not from malloc */
    h->pad = 0;
    {
        size_t total = sizeof(struct alloc_hdr) + h->size;
        total = (total + 4095) & ~(size_t)4095;
        (void)munmap((void *)h, total);
    }
}

void *calloc(size_t nmemb, size_t size)
{
    size_t n;
    void *p;

    if (size != 0 && nmemb > (size_t)-1 / size) {
        errno = ENOMEM;
        return NULL;
    }
    n = nmemb * size;
    p = malloc(n);
    if (p) memset(p, 0, n);
    return p;
}

void *realloc(void *ptr, size_t size)
{
    struct alloc_hdr *h;
    void *np;
    size_t old;

    if (!ptr) return malloc(size);
    if (size == 0) { free(ptr); return NULL; }
    h = ((struct alloc_hdr *)ptr) - 1;
    if (h->pad != HEAP_MAGIC) return NULL;
    old = h->size;
    np = malloc(size);
    if (!np) return NULL;
    memcpy(np, ptr, old < size ? old : size);
    free(ptr);
    return np;
}

/* ---- string and memory functions ---- */
void *memset(void *s, int c, size_t n)
{
    unsigned char *p = (unsigned char *)s;
    while (n--) *p++ = (unsigned char)c;
    return s;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--) *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    if (d == s || n == 0) return dst;
    if (d < s) {
        while (n--) *d++ = *s++;
    } else {
        d += n; s += n;
        while (n--) *--d = *--s;
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = (const unsigned char *)a;
    const unsigned char *q = (const unsigned char *)b;
    while (n--) {
        if (*p != *q) return (int)*p - (int)*q;
        p++; q++;
    }
    return 0;
}

void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    while (n--) {
        if (*p == (unsigned char)c) return (void *)p;
        p++;
    }
    return NULL;
}

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

size_t strnlen(const char *s, size_t max)
{
    size_t n = 0;
    while (n < max && s[n]) n++;
    return n;
}

int strcmp(const char *a, const char *b)
{
    const unsigned char *p = (const unsigned char *)a;
    const unsigned char *q = (const unsigned char *)b;
    while (*p && *p == *q) { p++; q++; }
    return (int)*p - (int)*q;
}

int strncmp(const char *a, const char *b, size_t n)
{
    const unsigned char *p = (const unsigned char *)a;
    const unsigned char *q = (const unsigned char *)b;
    while (n--) {
        if (*p != *q || *p == 0) return (int)*p - (int)*q;
        p++; q++;
    }
    return 0;
}

char *strcpy(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++) != 0) {}
    return dst;
}

char *strncpy(char *dst, const char *src, size_t n)
{
    size_t i = 0;
    for (; i < n && src[i]; i++) dst[i] = src[i];
    for (; i < n; i++) dst[i] = 0;
    return dst;
}

char *strcat(char *dst, const char *src)
{
    char *d = dst + strlen(dst);
    while ((*d++ = *src++) != 0) {}
    return dst;
}

char *strncat(char *dst, const char *src, size_t n)
{
    char *d = dst + strlen(dst);
    while (n-- && *src) *d++ = *src++;
    *d = 0;
    return dst;
}

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return NULL;
    }
}

char *strrchr(const char *s, int c)
{
    const char *last = NULL;
    for (;; s++) {
        if (*s == (char)c) last = s;
        if (!*s) return (char *)last;
    }
}

char *strstr(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    if (n == 0) return (char *)hay;
    for (; *hay; hay++)
        if (*hay == *needle && memcmp(hay, needle, n) == 0)
            return (char *)hay;
    return NULL;
}

char *strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

char *strndup(const char *s, size_t max)
{
    size_t n = strnlen(s, max);
    char *p = (char *)malloc(n + 1);
    if (p) { memcpy(p, s, n); p[n] = 0; }
    return p;
}

static int lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

int strcasecmp(const char *a, const char *b)
{
    const unsigned char *p = (const unsigned char *)a;
    const unsigned char *q = (const unsigned char *)b;
    int d;
    while ((d = lower(*p) - lower(*q)) == 0 && *p) { p++; q++; }
    return d;
}

int strncasecmp(const char *a, const char *b, size_t n)
{
    const unsigned char *p = (const unsigned char *)a;
    const unsigned char *q = (const unsigned char *)b;
    while (n--) {
        int d = lower(*p) - lower(*q);
        if (d) return d;
        if (!*p) return 0;
        p++; q++;
    }
    return 0;
}

/* ---- numbers and sorting ---- */
int abs(int x) { return x < 0 ? -x : x; }
long labs(long x) { return x < 0 ? -x : x; }

static int is_space(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

unsigned long strtoul(const char *s, char **end, int base)
{
    const char *p = s;
    unsigned long v = 0;
    int neg = 0, any = 0;

    while (is_space((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') { neg = (*p == '-'); p++; }
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2; base = 16;
    } else if (base == 0) {
        base = (*p == '0') ? 8 : 10;
    }
    if (base < 2 || base > 36) { if (end) *end = (char *)s; return 0; }
    for (;;) {
        int c = (unsigned char)*p, d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
        else break;
        if (d >= base) break;
        any = 1;
        if (v > ((unsigned long)-1 - (unsigned long)d) / (unsigned long)base) {
            errno = ERANGE;
            v = (unsigned long)-1;
        } else {
            v = v * (unsigned long)base + (unsigned long)d;
        }
        p++;
    }
    if (end) *end = (char *)(any ? p : s);
    return neg ? (unsigned long)-(long)v : v;
}

long strtol(const char *s, char **end, int base)
{
    const char *p = s;
    int neg = 0;
    unsigned long v;
    long lim;

    while (is_space((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') { neg = (*p == '-'); p++; }
    v = strtoul(p, end, base);
    if (neg) {
        lim = (long)((unsigned long)-1 >> 1);
        if (v > (unsigned long)lim + 1UL) { errno = ERANGE; return -lim - 1; }
        return -(long)v;
    }
    lim = (long)((unsigned long)-1 >> 1);
    if (v > (unsigned long)lim) { errno = ERANGE; return lim; }
    return (long)v;
}

int atoi(const char *s) { return (int)strtol(s, NULL, 10); }

void qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *))
{
    unsigned char *a = (unsigned char *)base;
    size_t gap, i, j, k;

    if (n < 2 || sz == 0) return;
    for (gap = n / 2; gap > 0; gap /= 2) {
        for (i = gap; i < n; i++) {
            j = i;
            while (j >= gap && cmp(a + (j - gap) * sz, a + j * sz) > 0) {
                unsigned char *x = a + (j - gap) * sz;
                unsigned char *y = a + j * sz;
                for (k = 0; k < sz; k++) {
                    unsigned char t = x[k]; x[k] = y[k]; y[k] = t;
                }
                j -= gap;
            }
        }
    }
}

/* ---- small stdio ---- */
#define STDIO_EOF (-1)
typedef struct bsd_file {
    int fd;
    int err;
    int eof;
    int is_std;
} FILE;

static FILE bsd_stdin  = { 0, 0, 0, 1 };
static FILE bsd_stdout = { 1, 0, 0, 1 };
static FILE bsd_stderr = { 2, 0, 0, 1 };
FILE *stdin  = &bsd_stdin;
FILE *stdout = &bsd_stdout;
FILE *stderr = &bsd_stderr;

FILE *fopen(const char *path, const char *mode)
{
    int flags, fd;
    FILE *f;

    if (!mode) { errno = EINVAL; return NULL; }
    switch (mode[0]) {
    case 'r': flags = O_RDONLY; break;
    case 'w': flags = O_WRONLY | O_CREAT | O_TRUNC; break;
    case 'a': flags = O_WRONLY | O_CREAT | O_APPEND; break;
    default: errno = EINVAL; return NULL;
    }
    for (const char *m = mode + 1; *m; m++) {
        if (*m == '+') flags = (flags & ~O_WRONLY) | O_RDWR;
    }
    fd = open(path, flags, 0666);
    if (fd < 0) return NULL;
    f = (FILE *)malloc(sizeof *f);
    if (!f) { close(fd); errno = ENOMEM; return NULL; }
    f->fd = fd; f->err = 0; f->eof = 0; f->is_std = 0;
    return f;
}

int fclose(FILE *f)
{
    int r;
    if (!f) return STDIO_EOF;
    r = close(f->fd);
    if (!f->is_std) free(f);
    return r == 0 ? 0 : STDIO_EOF;
}

int fflush(FILE *f) { (void)f; return 0; }

size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *f)
{
    const char *p = (const char *)ptr;
    size_t total, done = 0;

    if (!f || !ptr || size == 0 || nmemb == 0) return 0;
    if (nmemb > (size_t)-1 / size) { errno = EINVAL; return 0; }
    total = size * nmemb;
    while (done < total) {
        ssize_t n = write(f->fd, p + done, total - done);
        if (n <= 0) { f->err = 1; break; }
        done += (size_t)n;
    }
    return done / size;
}

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *f)
{
    char *p = (char *)ptr;
    size_t total, done = 0;

    if (!f || !ptr || size == 0 || nmemb == 0) return 0;
    if (nmemb > (size_t)-1 / size) { errno = EINVAL; return 0; }
    total = size * nmemb;
    while (done < total) {
        ssize_t n = read(f->fd, p + done, total - done);
        if (n == 0) { f->eof = 1; break; }
        if (n < 0) { f->err = 1; break; }
        done += (size_t)n;
    }
    return done / size;
}

int fputc(int c, FILE *f)
{
    unsigned char ch = (unsigned char)c;
    if (!f) return STDIO_EOF;
    return fwrite(&ch, 1, 1, f) == 1 ? ch : STDIO_EOF;
}

int putchar(int c) { return fputc(c, stdout); }

int fputs(const char *s, FILE *f)
{
    size_t n = strlen(s);
    return fwrite(s, 1, n, f) == n ? 0 : STDIO_EOF;
}

int puts(const char *s)
{
    if (fputs(s, stdout) == STDIO_EOF) return STDIO_EOF;
    return fputc('\n', stdout) == '\n' ? 0 : STDIO_EOF;
}

int fgetc(FILE *f)
{
    unsigned char ch;
    if (!f) return STDIO_EOF;
    return fread(&ch, 1, 1, f) == 1 ? ch : STDIO_EOF;
}

typedef struct fmt_out {
    char *buf;
    size_t cap;
    size_t len;
} fmt_out;

static void fmt_put(fmt_out *o, char c)
{
    if (o->buf && o->len + 1 < o->cap) o->buf[o->len] = c;
    o->len++;
}

static void fmt_repeat(fmt_out *o, char c, int n)
{
    while (n-- > 0) fmt_put(o, c);
}

static void fmt_str(fmt_out *o, const char *s, size_t n)
{
    while (n--) fmt_put(o, *s++);
}

/* format an unsigned integer in base 2..16, no sign */
static size_t fmt_utoa(char *dst, unsigned long long v, int base, int upper)
{
    char tmp[32];
    size_t n = 0, i;
    const char *dig = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do { tmp[n++] = dig[v % (unsigned)base]; v /= (unsigned)base; } while (v);
    for (i = 0; i < n; i++) dst[i] = tmp[n - 1 - i];
    return n;
}

int vsnprintf(char *buf, size_t cap, const char *fmt, va_list ap)
{
    fmt_out o;
    o.buf = buf; o.cap = cap; o.len = 0;

    for (; *fmt; fmt++) {
        int left = 0, plus = 0, space = 0, alt = 0, zero = 0;
        int width = 0, prec = -1, lng = 0;
        char conv;

        if (*fmt != '%') { fmt_put(&o, *fmt); continue; }
        fmt++;
        for (;; fmt++) {
            if (*fmt == '-') left = 1;
            else if (*fmt == '+') plus = 1;
            else if (*fmt == ' ') space = 1;
            else if (*fmt == '#') alt = 1;
            else if (*fmt == '0') zero = 1;
            else break;
        }
        if (*fmt == '*') { width = va_arg(ap, int); if (width < 0) { left = 1; width = -width; } fmt++; }
        else while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); fmt++; }
        if (*fmt == '.') {
            fmt++;
            prec = 0;
            if (*fmt == '*') { prec = va_arg(ap, int); if (prec < 0) prec = -1; fmt++; }
            else while (*fmt >= '0' && *fmt <= '9') { prec = prec * 10 + (*fmt - '0'); fmt++; }
        }
        for (;; fmt++) {
            if (*fmt == 'l') lng++;
            else if (*fmt == 'h') { /* ignore */ }
            else if (*fmt == 'z' || *fmt == 'j' || *fmt == 't') lng = 1;
            else break;
        }
        conv = *fmt;
        if (conv == 0) break;

        if (conv == '%') { fmt_put(&o, '%'); continue; }
        if (conv == 'c') {
            char c = (char)va_arg(ap, int);
            if (!left) fmt_repeat(&o, ' ', width - 1);
            fmt_put(&o, c);
            if (left) fmt_repeat(&o, ' ', width - 1);
            continue;
        }
        if (conv == 's') {
            const char *s = va_arg(ap, const char *);
            size_t n;
            if (!s) s = "(null)";
            n = prec >= 0 ? strnlen(s, (size_t)prec) : strlen(s);
            if (!left) fmt_repeat(&o, ' ', width - (int)n);
            fmt_str(&o, s, n);
            if (left) fmt_repeat(&o, ' ', width - (int)n);
            continue;
        }
        if (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'o' ||
            conv == 'x' || conv == 'X' || conv == 'p') {
            char digits[32], prefix[4];
            size_t nd, np = 0, total;
            int base = 10, upper = 0, neg = 0, zero_dig = 0;
            unsigned long long uv;

            if (conv == 'd' || conv == 'i') {
                long long sv;
                if (lng >= 2) sv = va_arg(ap, long long);
                else if (lng == 1) sv = va_arg(ap, long);
                else sv = va_arg(ap, int);
                if (sv < 0) { neg = 1; uv = (unsigned long long)(-(sv + 1)) + 1; }
                else uv = (unsigned long long)sv;
            } else if (conv == 'p') {
                uv = (unsigned long long)(uintptr_t)va_arg(ap, void *);
                base = 16; alt = 1; zero = 1; width = width ? width : 0;
            } else {
                if (lng >= 2) uv = va_arg(ap, unsigned long long);
                else if (lng == 1) uv = va_arg(ap, unsigned long);
                else uv = va_arg(ap, unsigned int);
                if (conv == 'o') base = 8;
                else if (conv == 'x') { base = 16; }
                else if (conv == 'X') { base = 16; upper = 1; }
            }
            nd = fmt_utoa(digits, uv, base, upper);
            if (prec == 0 && uv == 0) nd = 0;
            if (prec > 0 && (int)nd < prec) zero_dig = prec - (int)nd;
            if (neg) prefix[np++] = '-';
            else if (plus && (conv == 'd' || conv == 'i')) prefix[np++] = '+';
            else if (space && (conv == 'd' || conv == 'i')) prefix[np++] = ' ';
            else if (alt && (conv == 'x' || conv == 'X')) { prefix[np++] = '0'; prefix[np++] = (char)conv; }
            else if (alt && conv == 'o' && (nd == 0 || digits[0] != '0')) { prefix[np++] = '0'; }
            total = np + (size_t)zero_dig + nd;
            if (!left && !(zero && prec < 0)) fmt_repeat(&o, ' ', width - (int)total);
            fmt_str(&o, prefix, np);
            if (!left && zero && prec < 0) fmt_repeat(&o, '0', width - (int)total);
            fmt_repeat(&o, '0', zero_dig);
            fmt_str(&o, digits, nd);
            if (left) fmt_repeat(&o, ' ', width - (int)total);
            continue;
        }
        if (conv == 'f' || conv == 'F') {
            double v = va_arg(ap, double);
            char out[400], ibuf[64];
            size_t olen = 0, ilen, i;
            int neg = 0, p, k;
            unsigned long long ip, fp, scale;
            double frac;

            if (v != v) { fmt_str(&o, "nan", 3); continue; }
            if (v < 0) { neg = 1; v = -v; }
            if (v > 1e308) { fmt_str(&o, "inf", 3); continue; }
            if (prec < 0) prec = 6;
            if (prec > 9) prec = 9;
            if (v >= 1e18) {
                /* very large: print a representative integer part */
                ilen = fmt_utoa(ibuf, 1000000000000000000ULL, 10, 0);
                for (i = 0; i < 18 && ilen < sizeof ibuf; i++) ibuf[ilen++] = '0';
                frac = 0;
                scale = 1;
                for (p = 0; p < prec; p++) scale *= 10;
                fp = 0;
            } else {
                ip = (unsigned long long)v;
                frac = v - (double)ip;
                scale = 1;
                for (p = 0; p < prec; p++) scale *= 10;
                fp = (unsigned long long)(frac * (double)scale + 0.5);
                if (fp >= scale) { fp -= scale; ip++; }
                ilen = fmt_utoa(ibuf, ip, 10, 0);
            }
            if (neg) out[olen++] = '-';
            else if (plus) out[olen++] = '+';
            else if (space) out[olen++] = ' ';
            for (i = 0; i < ilen && olen < sizeof out - 16; i++) out[olen++] = ibuf[i];
            if (prec > 0 || alt) {
                char fbuf[16];
                out[olen++] = '.';
                for (k = prec - 1; k >= 0; k--) { fbuf[k] = (char)('0' + fp % 10); fp /= 10; }
                for (k = 0; k < prec; k++) out[olen++] = fbuf[k];
            }
            {
                int pad = width - (int)olen;
                if (!left && zero) {
                    if (neg || plus || space) {
                        fmt_put(&o, out[0]);
                        fmt_repeat(&o, '0', pad);
                        fmt_str(&o, out + 1, olen - 1);
                    } else {
                        fmt_repeat(&o, '0', pad);
                        fmt_str(&o, out, olen);
                    }
                } else {
                    if (!left) fmt_repeat(&o, ' ', pad);
                    fmt_str(&o, out, olen);
                    if (left) fmt_repeat(&o, ' ', pad);
                }
            }
            continue;
        }
        /* unknown conversion: print it literally */
        fmt_put(&o, '%');
        fmt_put(&o, conv);
    }
    if (cap) buf[o.len < cap ? o.len : cap - 1] = 0;
    return (int)o.len;
}

int snprintf(char *buf, size_t cap, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return n;
}

int vsprintf(char *buf, const char *fmt, va_list ap)
{
    return vsnprintf(buf, (size_t)-1, fmt, ap);
}

int sprintf(char *buf, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(buf, (size_t)-1, fmt, ap);
    va_end(ap);
    return n;
}

int vfprintf(FILE *f, const char *fmt, va_list ap)
{
    char small[1024];
    char *buf = small;
    int n;
    va_list copy;

    va_copy(copy, ap);
    n = vsnprintf(small, sizeof small, fmt, copy);
    va_end(copy);
    if (n < 0) return n;
    if ((size_t)n >= sizeof small) {
        buf = (char *)malloc((size_t)n + 1);
        if (buf) {
            va_copy(copy, ap);
            vsnprintf(buf, (size_t)n + 1, fmt, copy);
            va_end(copy);
        } else {
            buf = small;
            n = (int)sizeof small - 1;
        }
    }
    fwrite(buf, 1, (size_t)n, f);
    if (buf != small) free(buf);
    return n;
}

int fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}

void perror(const char *s)
{
    const char *msg = strerror(errno);
    if (s && *s) { fputs(s, stderr); fputs(": ", stderr); }
    fputs(msg, stderr);
    fputs("\n", stderr);
}

/* ---- strerror ---- */
const char *strerror(int e)
{
    switch (e) {
    case 0: return "No error";
    case EPERM: return "Operation not permitted";
    case ENOENT: return "No such file or directory";
    case ESRCH: return "No such process";
    case EINTR: return "Interrupted system call";
    case EIO: return "Input/output error";
    case EBADF: return "Bad file descriptor";
    case ECHILD: return "No child processes";
    case ENOMEM: return "Cannot allocate memory";
    case EACCES: return "Permission denied";
    case EFAULT: return "Bad address";
    case EBUSY: return "Device or resource busy";
    case EEXIST: return "File exists";
    case ENOTDIR: return "Not a directory";
    case EISDIR: return "Is a directory";
    case EINVAL: return "Invalid argument";
    case ENFILE: return "Too many open files in system";
    case EMFILE: return "Too many open files";
    case ENOTTY: return "Inappropriate ioctl for device";
    case ENOSPC: return "No space left on device";
    case ESPIPE: return "Illegal seek";
    case EPIPE: return "Broken pipe";
    case ERANGE: return "Numerical result out of range";
    case EAGAIN: return "Resource temporarily unavailable";
    case ENOSYS: return "Function not implemented";
    case ECONNREFUSED: return "Connection refused";
    case ENOTSOCK: return "Socket operation on non-socket";
    case EAFNOSUPPORT: return "Address family not supported";
    case EADDRINUSE: return "Address already in use";
    case EOPNOTSUPP: return "Operation not supported";
    case EINPROGRESS: return "Operation now in progress";
    default: return "Unknown error";
    }
}

/* ---- math ---- */
#define M_PI_ 3.14159265358979323846
#define M_PI2_ 1.57079632679489661923

double fabs(double x) { return x < 0 ? -x : x; }

double floor(double x)
{
    long long i;
    if (x >= 9007199254740992.0 || x <= -9007199254740992.0) return x;
    i = (long long)x;
    if ((double)i > x) i--;
    return (double)i;
}

double ceil(double x)
{
    long long i;
    if (x >= 9007199254740992.0 || x <= -9007199254740992.0) return x;
    i = (long long)x;
    if ((double)i < x) i++;
    return (double)i;
}

double round(double x)
{
    return x >= 0 ? floor(x + 0.5) : ceil(x - 0.5);
}

double sqrt(double x)
{
    double g;
    int i;
    if (x <= 0) return 0;
    g = x > 1 ? x : 1;
    for (i = 0; i < 64; i++) {
        double ng = 0.5 * (g + x / g);
        if (ng == g) break;
        g = ng;
    }
    return g;
}

static double taylor_sin(double y)
{
    double y2 = y * y;
    return y * (1.0 - y2 / 6.0 * (1.0 - y2 / 20.0 * (1.0 - y2 / 42.0 *
           (1.0 - y2 / 72.0 * (1.0 - y2 / 110.0 * (1.0 - y2 / 156.0))))));
}

static double taylor_cos(double y)
{
    double y2 = y * y;
    return 1.0 - y2 / 2.0 * (1.0 - y2 / 12.0 * (1.0 - y2 / 30.0 *
           (1.0 - y2 / 56.0 * (1.0 - y2 / 90.0 * (1.0 - y2 / 132.0)))));
}

static void sin_cos(double x, double *sp, double *cp)
{
    double y = x * (2.0 / M_PI_);
    long long n = (long long)(y >= 0 ? y + 0.5 : y - 0.5);
    double r = x - (double)n * M_PI2_;
    double s = taylor_sin(r);
    double c = taylor_cos(r);
    switch ((int)(n & 3)) {
    case 0: *sp = s;  *cp = c;  break;
    case 1: *sp = c;  *cp = -s; break;
    case 2: *sp = -s; *cp = -c; break;
    default: *sp = -c; *cp = s; break;
    }
}

double sin(double x) { double s, c; sin_cos(x, &s, &c); return s; }
double cos(double x) { double s, c; sin_cos(x, &s, &c); return c; }
double tan(double x) { double s, c; sin_cos(x, &s, &c); return s / c; }

/* ---- sockets, poll and select ---- */
typedef unsigned int socklen_t;
struct sockaddr { unsigned short sa_family; char sa_data[14]; };
struct pollfd { int fd; short events; short revents; };
typedef struct { unsigned char __bits[8]; } fd_set;

int socket(int domain, int type, int protocol)
{
    return (int)SC3(SYS_socket, domain, type, protocol);
}
int bind(int fd, const struct sockaddr *addr, socklen_t len)
{
    return (int)SC3(SYS_bind, fd, addr, len);
}
int listen(int fd, int backlog)
{
    return (int)SC2(SYS_listen, fd, backlog);
}
int accept(int fd, struct sockaddr *addr, socklen_t *len)
{
    return (int)SC3(SYS_accept, fd, addr, len);
}
int connect(int fd, const struct sockaddr *addr, socklen_t len)
{
    return (int)SC3(SYS_connect, fd, addr, len);
}
int setsockopt(int fd, int level, int optname, const void *optval, socklen_t optlen)
{
    return (int)SC5(SYS_setsockopt, fd, level, optname, optval, optlen);
}
ssize_t send(int fd, const void *buf, size_t len, int flags)
{
    return (ssize_t)SC6(SYS_sendto, fd, buf, len, flags, 0, 0);
}
ssize_t recv(int fd, void *buf, size_t len, int flags)
{
    return (ssize_t)SC6(SYS_recvfrom, fd, buf, len, flags, 0, 0);
}
int poll(struct pollfd *fds, unsigned long nfds, int timeout)
{
    return (int)SC3(SYS_poll, fds, nfds, timeout);
}
int select(int nfds, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv)
{
    return (int)SC5(SYS_select, nfds, r, w, e, tv);
}

/* ---- signal(): FreeBSD sigaction layout used by the kernel ---- */
void (*signal(int sig, void (*func)(int)))(int)
{
    struct { unsigned long long h; unsigned long long m; unsigned long long pad; int flags; int pad2; } act, old;
    memset(&act, 0, sizeof act);
    act.h = (unsigned long long)(unsigned long)func;
    if (SC3(SYS_sigaction, sig, &act, &old) != 0)
        return (void (*)(int))-1;  /* SIG_ERR */
    return (void (*)(int))(unsigned long)old.h;
}

/* ---- start-up: argc/argv/envp come from the kernel-built stack ---- */
extern int main(int argc, char **argv, char **envp);
void __bsd_crt_main(long argc, char **argv, char **envp)
{
    int rc;
    environ = envp;
    rc = main((int)argc, argv, envp);
    _exit(rc);
}

__asm__(
    ".globl _start\n"
    "_start:\n"
    "  xor %rbp, %rbp\n"
    "  mov (%rsp), %rdi\n"          /* argc */
    "  lea 8(%rsp), %rsi\n"         /* argv */
    "  lea 16(%rsp,%rdi,8), %rdx\n" /* envp */
    "  and $-16, %rsp\n"
    "  call __bsd_crt_main\n"
    "  hlt\n"
);
