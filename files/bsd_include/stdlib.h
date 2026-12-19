/* stdlib.h -- malloc and friends for the BSD-ABI libc layer */
#ifndef _BSD_STDLIB_H
#define _BSD_STDLIB_H

#include <stddef.h>
#include <bsd_types.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 0x7fffffff

void *malloc(size_t n);
void *calloc(size_t nmemb, size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);

int abs(int x);
long labs(long x);
int atoi(const char *s);
long strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);
void qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *));

char *getenv(const char *name);
int setenv(const char *name, const char *value, int overwrite);

void exit(int code) __attribute__((noreturn));
void _exit(int code) __attribute__((noreturn));

#endif
