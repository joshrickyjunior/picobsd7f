/* sys/ipc.h -- SysV IPC constants for the BSD-ABI libc layer */
#ifndef _BSD_SYS_IPC_H
#define _BSD_SYS_IPC_H

#include <bsd_types.h>
#include <bsd_syscall.h>

struct ipc_perm {
    unsigned int cuid, cgid, uid, gid;
    unsigned short mode, seq;
    int key;
};

#endif
