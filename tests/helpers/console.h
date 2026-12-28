// ORION App Tester - What the test helpers use of the console, declared without its SDK.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The helpers in this folder are built with a plain clang for the console's kind of system
// (x86_64 FreeBSD), so that the tests need no PS5 toolchain. Layouts and numbers are written
// out here a second time on purpose: they check the ones in src/helper/bsd.hpp.

#pragma once

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

typedef struct file FILE;
typedef struct dir DIR;
typedef long time_t;
typedef long ssize_t;
typedef void *pthread_t;
typedef void *pthread_mutex_t;
typedef void *pthread_cond_t;

struct timespec
{
    long tv_sec;
    long tv_nsec;
};
struct timeval
{
    long tv_sec;
    long tv_usec;
};
struct stat
{
    uint32_t st_dev, st_ino;
    uint16_t st_mode, st_nlink;
    uint32_t st_uid, st_gid, st_rdev;
    struct timespec st_atim, st_mtim, st_ctim;
    int64_t st_size, st_blocks;
    uint32_t st_blksize, st_flags, st_gen;
    int32_t st_lspare;
    struct timespec st_birthtim;
};
struct dirent
{
    uint32_t d_fileno;
    uint16_t d_reclen;
    uint8_t d_type, d_namlen;
    char d_name[256];
};
struct sockaddr_in
{
    uint8_t sin_len, sin_family;
    uint16_t sin_port;
    uint32_t sin_addr;
    char sin_zero[8];
};
struct tm
{
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
    long tm_gmtoff;
    const char *tm_zone;
};

enum
{
    O_RDONLY = 0,
    O_WRONLY = 1,
    O_RDWR = 2,
    O_APPEND = 8,
    O_CREAT = 0x200,
    O_TRUNC = 0x400,
    O_EXCL = 0x800,
    O_DIRECTORY = 0x20000,
    ENOENT = 2,
    EEXIST = 17,
    EBADF = 9,
    EFAULT = 14,
    ENOTDIR = 20,
    EINVAL = 22,
    EADDRINUSE = 48,
    ECONNREFUSED = 61,
    AF_INET = 2,
    SOCK_STREAM = 1,
    SOL_SOCKET = 0xFFFF,
    SO_KEEPALIVE = 8,
    SO_LINGER = 0x80,
    CLOCK_REALTIME = 0,
    CLOCK_MONOTONIC = 4,
};

int printf(const char *, ...);
int fprintf(FILE *, const char *, ...);
int snprintf(char *, size_t, const char *, ...);
int vsnprintf(char *, size_t, const char *, va_list);
int sscanf(const char *, const char *, ...);
FILE *fopen(const char *, const char *);
char *fgets(char *, int, FILE *);
size_t fread(void *, size_t, size_t, FILE *);
size_t fwrite(const void *, size_t, size_t, FILE *);
int fclose(FILE *);
int fflush(FILE *);
int fseek(FILE *, long, int);
long ftell(FILE *);

void *malloc(size_t);
void *calloc(size_t, size_t);
void *realloc(void *, size_t);
void free(void *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
char *strcpy(char *, const char *);
char *strcat(char *, const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strstr(const char *, const char *);
char *strchr(const char *, int);
char *strrchr(const char *, int);
long strtol(const char *, char **, int);
double strtod(const char *, char **);
void qsort(void *, size_t, size_t, int (*)(const void *, const void *));
double sqrt(double);
void exit(int) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));

int open(const char *, int, ...);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
int close(int);
long lseek(int, long, int);
ssize_t pread(int, void *, size_t, long);
ssize_t pwrite(int, const void *, size_t, long);
int ftruncate(int, long);
int stat(const char *, struct stat *);
int fstat(int, struct stat *);
int mkdir(const char *, int);
int rmdir(const char *);
int unlink(const char *);
int rename(const char *, const char *);
int getdents(int, char *, int);
DIR *opendir(const char *);
struct dirent *readdir(DIR *);
int closedir(DIR *);

int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
int pthread_mutex_init(pthread_mutex_t *, const void *);
int pthread_mutex_lock(pthread_mutex_t *);
int pthread_mutex_unlock(pthread_mutex_t *);
int pthread_cond_init(pthread_cond_t *, const void *);
int pthread_cond_wait(pthread_cond_t *, pthread_mutex_t *);
int pthread_cond_signal(pthread_cond_t *);

int socket(int, int, int);
int bind(int, const void *, uint32_t);
int listen(int, int);
int accept(int, void *, uint32_t *);
int connect(int, const void *, uint32_t);
int getsockname(int, void *, uint32_t *);
int setsockopt(int, int, int, const void *, uint32_t);
ssize_t send(int, const void *, size_t, int);
ssize_t recv(int, void *, size_t, int);
int shutdown(int, int);

time_t time(time_t *);
struct tm *gmtime_r(const time_t *, struct tm *);
time_t mktime(struct tm *);
int clock_gettime(int, struct timespec *);
unsigned sleep(unsigned);
int usleep(unsigned);

int *__error(void);
#define errno (*__error())

int sceUserServiceInitialize(const void *);
int sceUserServiceGetForegroundUser(int *);
int sceSystemServiceGetAppIdOfRunningBigApp(void);
int sceSystemServiceLaunchApp(const char *, char **, void *);
int sceKernelSendNotificationRequest(int, const void *, size_t, int);
