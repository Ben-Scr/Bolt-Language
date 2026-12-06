#pragma once
#include "PosixFile.h"
#include <dirent.h>
#include <stddef.h>
#include <stdio.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <linux/fs.h>
#include <sys/syscall.h>

static inline int bolt_posix_rename_noreplace(int from_fd, const char* from, int to_fd, const char* to) {
    return (int)syscall(SYS_renameat2, from_fd, from, to_fd, to, RENAME_NOREPLACE);
}
#endif

// All fields and flag values come from the target C SDK. In particular, a
// directory record is borrowed from readdir and may have variable size.
static int (*const bolt_posix_open_directory_at)(int, const char*, int, ...) = openat;
#if defined(__ANDROID__) && !defined(__LP64__)
#define bolt_posix_file_stat_at fstatat64
#else
#define bolt_posix_file_stat_at fstatat
#endif
typedef enum bolt_posix_directory_constants {
    BOLT_FS_NAME_OFFSET = offsetof(struct dirent, d_name),
    BOLT_FS_CWD = AT_FDCWD,
    BOLT_FS_NOFOLLOW = AT_SYMLINK_NOFOLLOW,
    BOLT_FS_REMOVE_DIR = AT_REMOVEDIR,
    BOLT_FS_RESERVE_FILE = O_RDONLY | O_CLOEXEC | O_CREAT | O_EXCL | O_NOFOLLOW,
    BOLT_FS_OPEN_DIR = O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW,
    BOLT_FS_COPY_SOURCE = O_RDONLY | O_CLOEXEC | O_NONBLOCK,
    BOLT_FS_COPY_DEST = O_WRONLY | O_CREAT | O_CLOEXEC | O_NONBLOCK,
    BOLT_FS_EXCL = O_EXCL,
    BOLT_FS_TYPE = S_IFMT,
    BOLT_FS_REGULAR = S_IFREG,
    BOLT_FS_DIR = S_IFDIR,
    BOLT_FS_LINK = S_IFLNK,
    BOLT_FS_EXIST = EEXIST,
    BOLT_FS_NOT_DIR = ENOTDIR,
    BOLT_FS_LOOP = ELOOP,
#ifdef __ANDROID__
    BOLT_FS_UNAVAILABLE = ENOSYS,
    BOLT_FS_UNSUPPORTED = EOPNOTSUPP,
    BOLT_FS_INVALID = EINVAL,
#endif
#if defined(__APPLE__)
    BOLT_FS_RENAME_EXCL = RENAME_EXCL,
#endif
} bolt_posix_directory_constants;
