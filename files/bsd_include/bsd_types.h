/* bsd_types.h -- basic types for the BSD-ABI libc layer */
#ifndef _BSD_TYPES_H
#define _BSD_TYPES_H

#include <stddef.h>
#include <stdint.h>

typedef long ssize_t;
typedef long off_t;
typedef long time_t;
typedef long suseconds_t;
typedef int pid_t;
typedef unsigned int uid_t;
typedef unsigned int gid_t;
typedef unsigned short mode_t;
typedef unsigned int socklen_t;
typedef unsigned int useconds_t;
typedef unsigned long long dev_t;
typedef unsigned long long ino_t;
typedef unsigned int nlink_t;
typedef int key_t;
typedef unsigned long nfds_t;

#endif
