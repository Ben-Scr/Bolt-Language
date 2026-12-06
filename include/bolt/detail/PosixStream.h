#pragma once
#include "PosixFile.h"
#include <unistd.h>

// off_t is 32-bit on legacy Bionic ABIs; Bolt stream offsets are always 64-bit.
#if defined(__ANDROID__) && !defined(__LP64__)
#define bolt_posix_stream_seek lseek64
#define bolt_posix_stream_resize ftruncate64
#else
#define bolt_posix_stream_seek lseek
#define bolt_posix_stream_resize ftruncate
#endif

typedef enum bolt_posix_stream_constants {
    BOLT_STREAM_READ = O_RDONLY | O_CLOEXEC,
    BOLT_STREAM_WRITE = O_WRONLY | O_CLOEXEC,
    BOLT_STREAM_READ_WRITE = O_RDWR | O_CLOEXEC,
    BOLT_STREAM_CREATE = O_CREAT,
    BOLT_STREAM_EXCLUSIVE = O_EXCL,
    BOLT_STREAM_TRUNCATE = O_TRUNC,
    BOLT_STREAM_APPEND = O_APPEND
} bolt_posix_stream_constants;
