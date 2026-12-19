/* bsd_hello.c -- smallest test for the BSD-ABI libc layer (no glibc). */
#include <stddef.h>

long write(int fd, const void *buf, unsigned long n);
void _exit(int code);

int main(int argc, char **argv, char **envp)
{
    const char msg[] = "bsd-abi ok\n";
    (void)argc; (void)argv; (void)envp;
    write(1, msg, sizeof(msg) - 1);
    return 0;
}
