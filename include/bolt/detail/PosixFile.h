#pragma once
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// The target SDK supplies these numeric values and the complete stat layout.
// Bionic's 32-bit ABI has separate entry points for large files.
#if defined(__ANDROID__) && !defined(__LP64__)
typedef struct stat64 bolt_posix_file_status;
static int (*const bolt_posix_file_open)(const char*, int, ...) = open64;
#define bolt_posix_file_stat fstat64
#else
typedef struct stat bolt_posix_file_status;
static int (*const bolt_posix_file_open)(const char*, int, ...) = open;
#define bolt_posix_file_stat fstat
#endif
// Android's fortified headers also declare overloads. An explicit C function
// type selects the matching libc entry when the generated code borrows it.
static ssize_t (*const bolt_posix_file_read)(int, void*, size_t) = read;
static ssize_t (*const bolt_posix_file_write)(int, const void*, size_t) = write;
typedef enum bolt_posix_file_constants {
    BOLT_FILE_READ = O_RDONLY | O_CLOEXEC,
    BOLT_FILE_CREATE = O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
    BOLT_FILE_APPEND = O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
    BOLT_FILE_EINTR = EINTR,
    BOLT_FILE_ENOENT = ENOENT,
    BOLT_FILE_EACCES = EACCES,
    BOLT_FILE_EPERM = EPERM
} bolt_posix_file_constants;
