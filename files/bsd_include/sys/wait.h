/* sys/wait.h -- wait calls for the BSD-ABI libc layer */
#ifndef _BSD_SYS_WAIT_H
#define _BSD_SYS_WAIT_H

#include <bsd_types.h>
#include <bsd_syscall.h>

int waitpid(int pid, int *status, int options);
int wait(int *status);
int wait4(int pid, int *status, int options, void *rusage);

#endif
