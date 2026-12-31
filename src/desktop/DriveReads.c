// Loaded into drive-stream-tests, on macOS and Linux. Notes every file in the folder PLAYER_READS_FOLDER that is opened,
// by which library, and every read of it.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <unistd.h>

static const char *folder;
static int notes = -1;

__attribute__((constructor)) static void begin(void) {
    const char *path = getenv("PLAYER_READS_NOTES");
    folder = getenv("PLAYER_READS_FOLDER");
    if (path && folder) notes = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
}

static void noteOpen(const char *path, const void *caller) {
    Dl_info from;
    char line[2 * MAXPATHLEN];
    if (notes < 0 || !strstr(path, folder)) return;
    const int error = errno;
    const int length = snprintf(line, sizeof line, "OPEN %s\t%s\n", dladdr(caller, &from) ? strrchr(from.dli_fname, '/') + 1 : "?", strrchr(path, '/') + 1);
    if (write(notes, line, (size_t)length) < 0) abort();
    errno = error;
}
// A place below zero means wherever the last read ended.
static void noteRead(int file, size_t count, off_t place) {
    char path[MAXPATHLEN + 1] = {0};
    if (notes < 0 || file == notes) return;
    const int error = errno;
#ifdef __APPLE__
    if (fcntl(file, F_GETPATH, path) < 0) path[0] = 0;
#else
    char link[80];
    snprintf(link, sizeof link, "/proc/self/fd/%d", file);
    if (readlink(link, path, MAXPATHLEN) < 0) path[0] = 0;
#endif
    if (strstr(path, folder)) {
        if (place < 0) place = lseek(file, 0, SEEK_CUR);
        if (dprintf(notes, "READ %lld %zu\n", (long long)place, count) < 0) abort();
    }
    errno = error;
}

#define MODE(flags) va_list rest; va_start(rest, flags); const int mode = va_arg(rest, int); va_end(rest)
#ifdef __APPLE__
static int noted_open(const char *path, int flags, ...) { MODE(flags); noteOpen(path, __builtin_return_address(0)); return open(path, flags, mode); }
static ssize_t noted_read(int file, void *data, size_t count) { noteRead(file, count, -1); return read(file, data, count); }
static ssize_t noted_pread(int file, void *data, size_t count, off_t place) { noteRead(file, count, place); return pread(file, data, count, place); }
__attribute__((used, section("__DATA,__interpose"))) static const struct { const void *ours, *theirs; } pairs[] = {
    {(const void *)noted_open, (const void *)open}, {(const void *)noted_read, (const void *)read}, {(const void *)noted_pread, (const void *)pread}};
#else
#define NEXT(name) static __typeof__(&name) next; if (!next) next = (__typeof__(&name))dlsym(RTLD_NEXT, #name)
#define OPEN(name) int name(const char *path, int flags, ...) { NEXT(name); MODE(flags); noteOpen(path, __builtin_return_address(0)); return next(path, flags, mode); }
OPEN(open)
OPEN(open64)
ssize_t read(int file, void *data, size_t count) { NEXT(read); noteRead(file, count, -1); return next(file, data, count); }
ssize_t pread(int file, void *data, size_t count, off_t place) { NEXT(pread); noteRead(file, count, place); return next(file, data, count, place); }
ssize_t pread64(int file, void *data, size_t count, off64_t place) { NEXT(pread64); noteRead(file, count, place); return next(file, data, count, place); }
ssize_t __read_chk(int file, void *data, size_t count, size_t room);
ssize_t __read_chk(int file, void *data, size_t count, size_t room) { NEXT(__read_chk); noteRead(file, count, -1); return next(file, data, count, room); }
#endif
