/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * Inject a move-back failure while orderDirectoryForPlayback() is rewriting a
 * folder. Qt's QFile::rename copies the file if rename(2) fails, so both the
 * rename and the destination write have to fail. Restore is left blocked as
 * well; the regression test then checks that staged tracks were not deleted.
 */

static int g_blocking;
static char g_album[PATH_MAX];

static int from_staging(const char *path)
{
    return path && strstr(path, ".lmp-reorder") != NULL;
}

static void remember_album(const char *dest)
{
    const char *slash;
    size_t n;

    if (!dest || g_album[0]) {
        return;
    }
    slash = strrchr(dest, '/');
    if (!slash || slash == dest) {
        return;
    }
    n = (size_t)(slash - dest);
    if (n >= sizeof(g_album)) {
        return;
    }
    memcpy(g_album, dest, n);
    g_album[n] = '\0';
}

static int in_album(const char *path)
{
    size_t n;

    if (!path || !g_album[0]) {
        return 0;
    }
    n = strlen(g_album);
    return strncmp(path, g_album, n) == 0 && (path[n] == '/' || path[n] == '\0');
}

static int resolve_at(int dirfd, const char *path, char *out, size_t out_size)
{
    char fdpath[64];
    char base[PATH_MAX];
    ssize_t n;

    if (!path || !out || out_size == 0) {
        return -1;
    }
    if (path[0] == '/') {
        snprintf(out, out_size, "%s", path);
        return 0;
    }
    if (dirfd == AT_FDCWD) {
        if (!getcwd(base, sizeof(base))) {
            return -1;
        }
    } else {
        snprintf(fdpath, sizeof(fdpath), "/proc/self/fd/%d", dirfd);
        n = readlink(fdpath, base, sizeof(base) - 1);
        if (n < 0) {
            return -1;
        }
        base[n] = '\0';
    }
    if (snprintf(out, out_size, "%s/%s", base, path) >= (int)out_size) {
        return -1;
    }
    return 0;
}

static int should_fail_rename(const char *oldpath, const char *newpath)
{
    if (from_staging(oldpath) && !from_staging(newpath)) {
        remember_album(newpath);
        g_blocking = 1;
        return 1;
    }
    return 0;
}

static int should_fail_write(const char *path, int flags)
{
    if (!g_blocking) {
        return 0;
    }
    if ((flags & (O_WRONLY | O_RDWR | O_CREAT | O_TRUNC)) == 0) {
        return 0;
    }
    return in_album(path);
}

int rename(const char *oldpath, const char *newpath)
{
    static int (*real_rename)(const char *, const char *);
    if (!real_rename) {
        real_rename = dlsym(RTLD_NEXT, "rename");
    }
    if (should_fail_rename(oldpath, newpath)) {
        errno = EIO;
        return -1;
    }
    return real_rename(oldpath, newpath);
}

int renameat(int oldfd, const char *oldpath, int newfd, const char *newpath)
{
    static int (*real_renameat)(int, const char *, int, const char *);
    char old_resolved[PATH_MAX];
    char new_resolved[PATH_MAX];

    if (!real_renameat) {
        real_renameat = dlsym(RTLD_NEXT, "renameat");
    }
    if (resolve_at(oldfd, oldpath, old_resolved, sizeof(old_resolved)) == 0
        && resolve_at(newfd, newpath, new_resolved, sizeof(new_resolved)) == 0
        && should_fail_rename(old_resolved, new_resolved)) {
        errno = EIO;
        return -1;
    }
    return real_renameat(oldfd, oldpath, newfd, newpath);
}

int renameat2(int oldfd, const char *oldpath, int newfd, const char *newpath, unsigned int flags)
{
    static int (*real_renameat2)(int, const char *, int, const char *, unsigned int);
    char old_resolved[PATH_MAX];
    char new_resolved[PATH_MAX];

    if (!real_renameat2) {
        real_renameat2 = dlsym(RTLD_NEXT, "renameat2");
    }
    if (resolve_at(oldfd, oldpath, old_resolved, sizeof(old_resolved)) == 0
        && resolve_at(newfd, newpath, new_resolved, sizeof(new_resolved)) == 0
        && should_fail_rename(old_resolved, new_resolved)) {
        errno = EIO;
        return -1;
    }
    return real_renameat2(oldfd, oldpath, newfd, newpath, flags);
}

static int fail_open_path(const char *path, int flags)
{
    if (should_fail_write(path, flags)) {
        errno = EIO;
        return 1;
    }
    return 0;
}

int open(const char *path, int flags, ...)
{
    static int (*real_open)(const char *, int, ...);
    mode_t mode = 0;

    if (!real_open) {
        real_open = dlsym(RTLD_NEXT, "open");
    }
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    if (fail_open_path(path, flags)) {
        return -1;
    }
    if (flags & O_CREAT) {
        return real_open(path, flags, mode);
    }
    return real_open(path, flags);
}

int open64(const char *path, int flags, ...)
{
    static int (*real_open64)(const char *, int, ...);
    mode_t mode = 0;

    if (!real_open64) {
        real_open64 = dlsym(RTLD_NEXT, "open64");
    }
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    if (fail_open_path(path, flags)) {
        return -1;
    }
    if (flags & O_CREAT) {
        return real_open64(path, flags, mode);
    }
    return real_open64(path, flags);
}

int openat(int dirfd, const char *path, int flags, ...)
{
    static int (*real_openat)(int, const char *, int, ...);
    char resolved[PATH_MAX];
    mode_t mode = 0;

    if (!real_openat) {
        real_openat = dlsym(RTLD_NEXT, "openat");
    }
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    if (resolve_at(dirfd, path, resolved, sizeof(resolved)) == 0 && fail_open_path(resolved, flags)) {
        return -1;
    }
    if (flags & O_CREAT) {
        return real_openat(dirfd, path, flags, mode);
    }
    return real_openat(dirfd, path, flags);
}

int openat64(int dirfd, const char *path, int flags, ...)
{
    static int (*real_openat64)(int, const char *, int, ...);
    char resolved[PATH_MAX];
    mode_t mode = 0;

    if (!real_openat64) {
        real_openat64 = dlsym(RTLD_NEXT, "openat64");
    }
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    if (resolve_at(dirfd, path, resolved, sizeof(resolved)) == 0 && fail_open_path(resolved, flags)) {
        return -1;
    }
    if (flags & O_CREAT) {
        return real_openat64(dirfd, path, flags, mode);
    }
    return real_openat64(dirfd, path, flags);
}

int creat(const char *path, mode_t mode)
{
    static int (*real_creat)(const char *, mode_t);
    if (!real_creat) {
        real_creat = dlsym(RTLD_NEXT, "creat");
    }
    if (fail_open_path(path, O_WRONLY | O_CREAT | O_TRUNC)) {
        return -1;
    }
    return real_creat(path, mode);
}
