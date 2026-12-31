// Loaded into Player by smoke.sh, on macOS and Linux. Notes every question that the window's thread asks the system about
// files in the folder PLAYER_WATCHED_FOLDER, and where it comes from. There shouldn't be any: a drive that doesn't answer
// would freeze the window.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/attr.h>
#include <sys/mount.h>
#else
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#endif

static const char *folder;
static int notes = -1;

static int windowThread(void) {
#ifdef __APPLE__
    return pthread_main_np();
#else
    return syscall(SYS_gettid) == getpid();
#endif
}

static void note(const char *function, const char *path) {
    if (!folder || !path || !strstr(path, folder) || !windowThread()) return;
    const int error = errno;
    char line[1200];
    void *callers[40];
    const int length = snprintf(line, sizeof line, "%s %s\n", function, path);
    if (write(notes, line, length < (int)sizeof line ? length : (int)sizeof line - 1) < 0) abort();
    backtrace_symbols_fd(callers, backtrace(callers, 40), notes);
    errno = error;
}

__attribute__((constructor)) static void begin(void) {
    const char *path = getenv("PLAYER_WATCH_NOTES"), *watched = getenv("PLAYER_WATCHED_FOLDER");
    if (!path || !watched) return;
    notes = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (notes < 0 || write(notes, "watching\n", 9) != 9) return;
    // The programs that Player starts aren't watched.
    unsetenv("LD_PRELOAD");
    unsetenv("DYLD_INSERT_LIBRARIES");
    folder = strdup(watched);
}

#ifdef __APPLE__
#define WATCH(type, name, path, declared, passed) \
    static type watched_##name declared { note(#name, path); return name passed; } \
    __attribute__((used, section("__DATA,__interpose"))) static const struct { const void *ours, *theirs; } \
        pair_##name = {(const void *)watched_##name, (const void *)name};
#define WATCH_OPEN(name, declared, passed) \
    static int watched_##name declared { va_list rest; va_start(rest, flags); const int mode = va_arg(rest, int); va_end(rest); \
        note(#name, path); return name passed; } \
    __attribute__((used, section("__DATA,__interpose"))) static const struct { const void *ours, *theirs; } \
        pair_##name = {(const void *)watched_##name, (const void *)name};
#else
#define WATCH(type, name, path, declared, passed) \
    type name declared { static __typeof__(&name) next; if (!next) next = (__typeof__(&name))dlsym(RTLD_NEXT, #name); \
        note(#name, path); return next passed; }
#define WATCH_OPEN(name, declared, passed) \
    int name declared { static __typeof__(&name) next; if (!next) next = (__typeof__(&name))dlsym(RTLD_NEXT, #name); \
        va_list rest; va_start(rest, flags); const int mode = va_arg(rest, int); va_end(rest); \
        note(#name, path); return next passed; }
#endif

WATCH(int, stat, p, (const char *p, struct stat *b), (p, b))
WATCH(int, lstat, p, (const char *p, struct stat *b), (p, b))
WATCH(int, fstatat, p, (int d, const char *p, struct stat *b, int f), (d, p, b, f))
WATCH(int, access, p, (const char *p, int m), (p, m))
WATCH(int, faccessat, p, (int d, const char *p, int m, int f), (d, p, m, f))
WATCH(char *, realpath, p, (const char *p, char *b), (p, b))
WATCH(ssize_t, readlink, p, (const char *p, char *b, size_t n), (p, b, n))
WATCH(DIR *, opendir, p, (const char *p), (p))
WATCH(int, statfs, p, (const char *p, struct statfs *b), (p, b))
WATCH_OPEN(open, (const char *path, int flags, ...), (path, flags, mode))
WATCH_OPEN(openat, (int directory, const char *path, int flags, ...), (directory, path, flags, mode))
#ifdef __APPLE__
WATCH(int, getattrlist, p, (const char *p, void *a, void *b, size_t n, unsigned int o), (p, a, b, n, o))
WATCH(ssize_t, getxattr, p, (const char *p, const char *k, void *b, size_t n, u_int32_t at, int o), (p, k, b, n, at, o))
WATCH(ssize_t, listxattr, p, (const char *p, char *b, size_t n, int o), (p, b, n, o))
#else
WATCH(int, stat64, p, (const char *p, struct stat64 *b), (p, b))
WATCH(int, lstat64, p, (const char *p, struct stat64 *b), (p, b))
WATCH(int, fstatat64, p, (int d, const char *p, struct stat64 *b, int f), (d, p, b, f))
WATCH(int, statx, p, (int d, const char *p, int f, unsigned m, struct statx *b), (d, p, f, m, b))
WATCH(int, eaccess, p, (const char *p, int m), (p, m))
WATCH(int, euidaccess, p, (const char *p, int m), (p, m))
WATCH(int, statfs64, p, (const char *p, struct statfs64 *b), (p, b))
WATCH(int, statvfs, p, (const char *p, struct statvfs *b), (p, b))
WATCH(int, statvfs64, p, (const char *p, struct statvfs64 *b), (p, b))
WATCH(ssize_t, getxattr, p, (const char *p, const char *k, void *b, size_t n), (p, k, b, n))
WATCH(ssize_t, listxattr, p, (const char *p, char *b, size_t n), (p, b, n))
WATCH_OPEN(open64, (const char *path, int flags, ...), (path, flags, mode))
WATCH_OPEN(openat64, (int directory, const char *path, int flags, ...), (directory, path, flags, mode))
#endif
