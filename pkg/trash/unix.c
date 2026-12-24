// Unix calls for lib.rs and freedesktop.rs missing from Blood's Fs service.
// Claim the destination in the kernel even when exclusive rename is unavailable.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Avoid changing directory timestamps by creating a placeholder inside the
// source. Resolve only the parent so an existing destination link stays a collision.
// If resolution fails, rename still enforces the ancestry check.
static int inside_source(const char *source, const char *destination) {
    const char *slash = strrchr(destination, '/');
    size_t length = slash ? (size_t)(slash - destination) + 1 : 0;
    char parent[PATH_MAX], from[PATH_MAX], to[PATH_MAX];
    if (length >= sizeof parent) return 0;
    memcpy(parent, destination, length);
    parent[length] = '\0';
    if (!realpath(source, from) || !realpath(length ? parent : ".", to)) return 0;

    size_t n = strlen(from);
    return strncmp(from, to, n) == 0 && (to[n] == '\0' || to[n] == '/');
}

int red_trash_move_fallback(const char *source, const char *destination) {
    struct stat entry;
    if (lstat(source, &entry) < 0) return -1;

    if (S_ISDIR(entry.st_mode)) {
        if (inside_source(source, destination)) {
            errno = EINVAL;
            return -1;
        }
        // Only an empty directory can be replaced by rename or removed by rmdir.
        if (mkdir(destination, S_IRWXU) < 0) return -1;
        if (rename(source, destination) == 0) return 0;
        int error = errno;
        rmdir(destination);
        errno = error;
    } else {
        // With flags zero, linkat links even a dangling symlink as itself.
        if (linkat(AT_FDCWD, source, AT_FDCWD, destination, 0) < 0) return -1;
        if (unlink(source) == 0) return 0;
        int error = errno;
        unlink(destination);
        errno = error;
    }
    return -1;
}

int red_trash_move(const char *source, const char *destination) {
#ifdef __APPLE__
    int result = renamex_np(source, destination, RENAME_EXCL);
#else
    int result = renameat2(AT_FDCWD, source, AT_FDCWD, destination, RENAME_NOREPLACE);
#endif
    if (result == 0) return 0;
    // EINVAL can also mean a move into a descendant. Plain rename rejects it too.
    if (errno == ENOTSUP || errno == EOPNOTSUPP || errno == ENOSYS || errno == EINVAL)
        return red_trash_move_fallback(source, destination);
    return -1;
}

int red_trash_realpath(const char *path, unsigned char *out, size_t capacity) {
    char resolved[PATH_MAX];
    if (!realpath(path, resolved)) return -1;
    size_t length = strlen(resolved);
    if (length > capacity) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(out, resolved, length);
    return (int)length;
}

int red_trash_message(int code, unsigned char *out, size_t capacity) {
    return snprintf((char *)out, capacity, "%s", strerror(code));
}
