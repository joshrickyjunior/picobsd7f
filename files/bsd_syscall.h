/*
 * bsd_syscall.h -- FreeBSD amd64 system-call numbers, error numbers and the
 * raw system-call helper used by the BSD libc layer for xmicro.
 *
 * ABI rules (FreeBSD amd64):
 *   - number in RAX, arguments in RDI, RSI, RDX, R10, R8, R9
 *   - success: RAX = result, CF = 0
 *   - error:   RAX = errno value, CF = 1
 */
#ifndef BSD_SYSCALL_H
#define BSD_SYSCALL_H

/* ---- FreeBSD amd64 syscall numbers (sys/kern/syscalls.master) ---- */
#define SYS_exit          1
#define SYS_fork          2
#define SYS_read          3
#define SYS_write         4
#define SYS_open          5
#define SYS_close         6
#define SYS_wait4         7
#define SYS_link          9
#define SYS_unlink        10
#define SYS_chdir         12
#define SYS_fchdir        13
#define SYS_chmod         15
#define SYS_chown         16
#define SYS_break         17      /* brk */
#define SYS_getpid        20
#define SYS_getuid        24
#define SYS_geteuid       25
#define SYS_recvmsg       27
#define SYS_sendmsg       28
#define SYS_recvfrom      29
#define SYS_accept        30
#define SYS_getpeername   31
#define SYS_getsockname   32
#define SYS_access        33
#define SYS_kill          37
#define SYS_getppid       39
#define SYS_dup           41
#define SYS_getegid       43
#define SYS_getgid        47
#define SYS_sigaltstack   53
#define SYS_ioctl         54
#define SYS_execve        59
#define SYS_umask         60
#define SYS_munmap        73
#define SYS_mprotect      74
#define SYS_getpgrp       81
#define SYS_setpgid       82
#define SYS_dup2          90
#define SYS_fcntl         92
#define SYS_select        93
#define SYS_socket        97
#define SYS_connect       98
#define SYS_bind          104
#define SYS_setsockopt    105
#define SYS_listen        106
#define SYS_gettimeofday  116
#define SYS_sendto        133
#define SYS_setsid        147
#define SYS_sysarch       165
#define SYS_sysctl        202
#define SYS_poll          209
#define SYS_shmat         228
#define SYS_shmdt         230
#define SYS_shmget        231
#define SYS_clock_gettime 232
#define SYS_clock_getres  234
#define SYS_nanosleep     240
#define SYS_sigprocmask   340
#define SYS_sigpending    343
#define SYS_sigaction     416
#define SYS_sigreturn     417
#define SYS_mmap          477
#define SYS_lseek         478
#define SYS_truncate      479
#define SYS_ftruncate     480
#define SYS_posix_openpt  504
#define SYS_shmctl        512
#define SYS_ppoll         545
#define SYS_fstat         551
#define SYS_fstatat       552
#define SYS_mkdir         136

/* ---- FreeBSD error numbers ---- */
#define EPERM        1
#define ENOENT       2
#define ESRCH        3
#define EINTR        4
#define EIO          5
#define ENXIO        6
#define E2BIG        7
#define ENOEXEC      8
#define EBADF        9
#define EDEADLK     11
#define ECHILD      10
#define ENOMEM      12
#define EACCES      13
#define EFAULT      14
#define EBUSY       16
#define EEXIST      17
#define ENODEV      19
#define ENOTDIR     20
#define EISDIR      21
#define EINVAL      22
#define ENFILE      23
#define EMFILE      24
#define ENOTTY      25
#define ENOSPC      28
#define ESPIPE      29
#define EROFS       30
#define EPIPE       32
#define ERANGE      34
#define EAGAIN      35
#define EWOULDBLOCK EAGAIN
#define ENOSYS      78
#define ENAMETOOLONG 63
#define ENOTEMPTY   66
#define EOVERFLOW   84
#define EILSEQ      86
#define ECONNREFUSED 61
#define ENOTSOCK    38
#define EAFNOSUPPORT 47
#define EADDRINUSE  48
#define EOPNOTSUPP  45
#define EINPROGRESS 36

/* ---- BSD flag values (different from Linux) ---- */
#define O_RDONLY   0x0000
#define O_WRONLY   0x0001
#define O_RDWR     0x0002
#define O_NONBLOCK 0x0004
#define O_APPEND   0x0008
#define O_CREAT    0x0200
#define O_TRUNC    0x0400
#define O_EXCL     0x0800
#define O_NOCTTY   0x8000
#define O_CLOEXEC  0x100000

#define MAP_ANON   0x1000
#define MAP_FIXED  0x0010

#define SOCK_NONBLOCK 0x20000000
#define SOCK_CLOEXEC  0x10000000

/* ---- socket constants ---- */
#define AF_UNIX      1
#define AF_INET      2
#define PF_UNIX      AF_UNIX
#define SOCK_STREAM  1
#define SOCK_DGRAM   2
#define SOL_SOCKET   0xffff
#define SO_REUSEADDR 0x4
#define MSG_NOSIGNAL 0x20000

/* ---- wait options and status macros ---- */
#define WNOHANG    1
#define WUNTRACED  2
#define WIFEXITED(s)    (((s) & 0x7f) == 0)
#define WEXITSTATUS(s)  (((s) >> 8) & 0xff)
#define WIFSIGNALED(s)  ((((s) & 0x7f) + 1) >= 2)
#define WTERMSIG(s)     ((s) & 0x7f)
#define WIFSTOPPED(s)   (((s) & 0xff) == 0x7f)
#define WSTOPSIG(s)     WEXITSTATUS(s)

/* ---- clocks ---- */
#define CLOCK_REALTIME   0
#define CLOCK_MONOTONIC  4

/* ---- SysV shared memory ---- */
#define IPC_PRIVATE 0
#define IPC_CREAT   01000
#define IPC_RMID    0
#define IPC_SET     1
#define IPC_STAT    2
#define SHM_RDONLY  010000

/* ---- PTY ioctls: Linux numbers, the ones the kernel accepts ---- */
#define TIOCGPTN    0x80045430
#define TIOCSPTLCK  0x40045431

#endif /* BSD_SYSCALL_H */
