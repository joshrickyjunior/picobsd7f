/* unistd.h -- POSIX wrappers for the BSD-ABI libc layer */
#ifndef _BSD_UNISTD_H
#define _BSD_UNISTD_H

#include <bsd_types.h>
#include <bsd_syscall.h>

#define STDIN_FILENO  0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2

#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

extern char **environ;

ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
int close(int fd);
long lseek(int fd, long off, int whence);
int access(const char *path, int mode);
int unlink(const char *path);
int chdir(const char *path);

int fork(void);
int execve(const char *path, char *const argv[], char *const envp[]);
int execl(const char *path, const char *arg, ...);
int getpid(void);
int getppid(void);
int getuid(void);
int geteuid(void);
int getgid(void);
int getegid(void);
int kill(int pid, int sig);
int setpgid(int pid, int pgid);
int setsid(void);
int dup(int fd);
int dup2(int oldfd, int newfd);
void _exit(int code) __attribute__((noreturn));

int usleep(useconds_t usec);
int sleep(unsigned int sec);

int posix_openpt(int flags);
int grantpt(int fd);
int unlockpt(int fd);
char *ptsname(int fd);

void *brk(void *addr);
int isatty(int fd);

#endif
