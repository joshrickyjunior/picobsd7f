/* sys/un.h -- UNIX-domain socket address for the BSD-ABI libc layer */
#ifndef _BSD_SYS_UN_H
#define _BSD_SYS_UN_H

#include <bsd_types.h>
#include <sys/socket.h>

/* Layout matches what the kernel reads: family at 0, path at 2. */
struct sockaddr_un {
    sa_family_t sun_family;
    char sun_path[108];
};

#endif
