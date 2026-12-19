/* netinet/in.h -- minimal INET definitions for the BSD-ABI libc layer */
#ifndef _BSD_NETINET_IN_H
#define _BSD_NETINET_IN_H

#include <sys/socket.h>

#define IPPROTO_TCP 6
#define INADDR_ANY 0
#define htons(x) ((unsigned short)((((unsigned short)(x) & 0xff) << 8) | (((unsigned short)(x) & 0xff00) >> 8)))
#define ntohs(x) htons(x)
#define htonl(x) ((((unsigned int)(x) & 0xff) << 24) | (((unsigned int)(x) & 0xff00) << 8) | (((unsigned int)(x) & 0xff0000) >> 8) | (((unsigned int)(x) & 0xff000000) >> 24))
#define ntohl(x) htonl(x)

#endif
