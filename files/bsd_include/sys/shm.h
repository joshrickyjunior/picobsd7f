/* sys/shm.h -- SysV shared memory for the BSD-ABI libc layer */
#ifndef _BSD_SYS_SHM_H
#define _BSD_SYS_SHM_H

#include <bsd_types.h>
#include <bsd_syscall.h>
#include <sys/ipc.h>

struct shmid_ds {
    struct ipc_perm shm_perm;
    size_t shm_segsz;
    int shm_lpid, shm_cpid;
    unsigned int shm_nattch;
    long shm_atime, shm_dtime, shm_ctime;
};

int shmget(int key, size_t size, int shmflg);
void *shmat(int shmid, const void *shmaddr, int shmflg);
int shmdt(const void *shmaddr);
int shmctl(int shmid, int cmd, struct shmid_ds *buf);

#endif
