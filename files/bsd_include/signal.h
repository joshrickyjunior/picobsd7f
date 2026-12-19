/* signal.h -- signals for the BSD-ABI libc layer */
#ifndef _BSD_SIGNAL_H
#define _BSD_SIGNAL_H

#include <bsd_types.h>

typedef int sig_atomic_t;

typedef struct {
    unsigned int __bits[4];
} sigset_t;

struct sigaction {
    union {
        void (*sa_handler)(int);
        void (*sa_sigaction)(int, void *, void *);
    } __sigaction_u;
    sigset_t sa_mask;
    int sa_flags;
};

#define SIG_DFL ((void (*)(int))0)
#define SIG_IGN ((void (*)(int))1)
#define SIG_ERR ((void (*)(int))-1)

/* numbers match the kernel (Linux values) */
#define SIGHUP      1
#define SIGINT      2
#define SIGQUIT     3
#define SIGILL      4
#define SIGTRAP     5
#define SIGABRT     6
#define SIGBUS      7
#define SIGFPE      8
#define SIGKILL     9
#define SIGUSR1    10
#define SIGSEGV    11
#define SIGUSR2    12
#define SIGPIPE    13
#define SIGALRM    14
#define SIGTERM    15
#define SIGCHLD    17
#define SIGCONT    18
#define SIGSTOP    19
#define SIGTSTP    20
#define SIGTTIN    21
#define SIGTTOU    22
#define SIGWINCH   28

#define SIG_BLOCK   1
#define SIG_UNBLOCK 2
#define SIG_SETMASK 3

void (*signal(int sig, void (*func)(int)))(int);
int sigaction(int sig, const void *act, void *oact);
int sigprocmask(int how, const void *set, void *oset);

#endif
