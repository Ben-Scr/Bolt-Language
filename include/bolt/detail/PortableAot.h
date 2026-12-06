#pragma once
// Compile this header as C in one translation unit per direct AOT module.
// Target headers supply flags, struct stat and variadic C calling conventions.
// Each script archive carries the same SDK definitions. A force-loaded group
// shares these functions and the ECS counter while every script entry stays strong.
#define BOLT_PORTABLE_ABI_IMPLEMENTATION __attribute__((weak))
#include "ConsoleAbi.h"
#include "PosixDirectory.h"
#include "PosixStream.h"
#include <stdint.h>
#include <time.h>
#include "EcsWorld.h"
BOLT_PORTABLE_ABI_IMPLEMENTATION uint64_t* bolt_aot_ecs_world(void) { return &bolt_ecs_world_counter; }
#ifdef __ANDROID__
#define BOLT_DIAGNOSTIC_LINKAGE BOLT_PORTABLE_ABI_IMPLEMENTATION
#include "DiagnosticUnwind.h"
#undef BOLT_DIAGNOSTIC_LINKAGE
BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_rename_noreplace(int from_fd, const char* from, int to_fd, const char* to) {
    return bolt_posix_rename_noreplace(from_fd, from, to_fd, to);
}
#endif
#ifdef __EMSCRIPTEN__
#include "WebRandom.h"
#endif

BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_file_constant(int index) {
    static const int values[] = {
        BOLT_FILE_READ, BOLT_FILE_CREATE, BOLT_FILE_APPEND,
        BOLT_FILE_EINTR, BOLT_FILE_ENOENT, BOLT_FILE_EACCES,
        BOLT_FILE_EPERM,
    };
    return (unsigned)index < sizeof(values)/sizeof(*values) ? values[index] : 0;
}

BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_stream_constant(int index) {
    static const int values[] = {
        BOLT_STREAM_READ, BOLT_STREAM_WRITE, BOLT_STREAM_READ_WRITE,
        BOLT_STREAM_CREATE, BOLT_STREAM_EXCLUSIVE, BOLT_STREAM_TRUNCATE,
        BOLT_STREAM_APPEND,
    };
    return (unsigned)index < sizeof(values)/sizeof(*values) ? values[index] : 0;
}

BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_directory_constant(int index) {
    static const int values[] = {
        BOLT_FS_NAME_OFFSET, BOLT_FS_CWD, BOLT_FS_NOFOLLOW,
        BOLT_FS_REMOVE_DIR, BOLT_FS_OPEN_DIR, BOLT_FS_RESERVE_FILE,
        BOLT_FS_COPY_SOURCE, BOLT_FS_COPY_DEST, BOLT_FS_EXCL,
        BOLT_FS_TYPE, BOLT_FS_REGULAR, BOLT_FS_DIR,
        BOLT_FS_LINK, BOLT_FS_EXIST, BOLT_FS_NOT_DIR,
        BOLT_FS_LOOP,
#ifdef __ANDROID__
        BOLT_FS_UNAVAILABLE, BOLT_FS_UNSUPPORTED, BOLT_FS_INVALID,
#elif defined(__APPLE__)
        BOLT_FS_RENAME_EXCL,
#endif
    };
    return (unsigned)index < sizeof(values)/sizeof(*values) ? values[index] : 0;
}

struct bolt_aot_file_info {
    int64_t size;
    uint64_t device, inode;
    uint32_t mode;
};
static void bolt_aot_copy_status(struct bolt_aot_file_info* dest, const bolt_posix_file_status* st) {
    dest->size = st->st_size;
    dest->device = st->st_dev;
    dest->inode = st->st_ino;
    dest->mode = st->st_mode;
}
BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_fstat(int fd, struct bolt_aot_file_info* dest) {
    bolt_posix_file_status st;
    int rc = bolt_posix_file_stat(fd, &st);
    if (rc == 0) bolt_aot_copy_status(dest, &st);
    return rc;
}
BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_fstatat(int fd, const char* path, struct bolt_aot_file_info* dest, int flags) {
    bolt_posix_file_status st;
    int rc = bolt_posix_file_stat_at(fd, path, &st, flags);
    if (rc == 0) bolt_aot_copy_status(dest, &st);
    return rc;
}
BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_open(const char* path, int flags, unsigned mode) { return bolt_posix_file_open(path, flags, mode); }
BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_opendir_at(int fd, const char* path, int flags) { return bolt_posix_open_directory_at(fd, path, flags); }
BOLT_PORTABLE_ABI_IMPLEMENTATION int64_t bolt_aot_seek(int fd, int64_t offset, int origin) { return bolt_posix_stream_seek(fd, offset, origin); }
BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_resize(int fd, int64_t length) { return bolt_posix_stream_resize(fd, length); }

struct bolt_aot_clock_sample { int64_t seconds, nanoseconds; };
struct bolt_aot_calendar {
    int32_t second, minute, hour, day, month, year, dst;
    int64_t offset;
};
static void bolt_aot_copy_calendar(struct bolt_aot_calendar* dest, const struct tm* src) {
    dest->second = src->tm_sec;
    dest->minute = src->tm_min;
    dest->hour = src->tm_hour;
    dest->day = src->tm_mday;
    dest->month = src->tm_mon;
    dest->year = src->tm_year;
    dest->dst = src->tm_isdst;
    dest->offset = src->tm_gmtoff;
}
BOLT_PORTABLE_ABI_IMPLEMENTATION int bolt_aot_clock(int clock, struct bolt_aot_clock_sample* sample) {
    struct timespec native;
    int rc = clock_gettime(clock, &native);
    if (rc == 0) {
        sample->seconds = native.tv_sec;
        sample->nanoseconds = native.tv_nsec;
    }
    return rc;
}
BOLT_PORTABLE_ABI_IMPLEMENTATION struct bolt_aot_calendar* bolt_aot_localtime(const int64_t* stamp, struct bolt_aot_calendar* dest) {
    time_t seconds = (time_t)*stamp;
    struct tm calendar;
    if ((int64_t)seconds != *stamp || !localtime_r(&seconds, &calendar)) return NULL;
    bolt_aot_copy_calendar(dest, &calendar);
    return dest;
}
BOLT_PORTABLE_ABI_IMPLEMENTATION int64_t bolt_aot_mktime(struct bolt_aot_calendar* calendar) {
    struct tm native = {
        .tm_sec = calendar->second, .tm_min = calendar->minute, .tm_hour = calendar->hour,
        .tm_mday = calendar->day, .tm_mon = calendar->month, .tm_year = calendar->year,
        .tm_isdst = calendar->dst,
    };
    time_t result = mktime(&native);
    bolt_aot_copy_calendar(calendar, &native);
    return (int64_t)result;
}

#include <pthread.h>
#ifdef __EMSCRIPTEN__
#define BOLT_LOCK_STORAGE_BYTES 96
#else
#define BOLT_LOCK_STORAGE_BYTES 64
#endif
_Static_assert(sizeof(pthread_cond_t) <= BOLT_LOCK_STORAGE_BYTES && sizeof(pthread_mutex_t) <= BOLT_LOCK_STORAGE_BYTES &&
               _Alignof(pthread_cond_t) <= _Alignof(uint64_t) && _Alignof(pthread_mutex_t) <= _Alignof(uint64_t),
               "The target pthread objects must fit Bolt LockStorage");
#undef BOLT_LOCK_STORAGE_BYTES
#ifdef __ANDROID__
_Static_assert(sizeof(pthread_t) == sizeof(void*) && sizeof(pthread_key_t) == sizeof(uint32_t) &&
               sizeof(pthread_condattr_t) <= sizeof(uint64_t), "Unexpected Android pthread ABI");
#endif

#undef BOLT_PORTABLE_ABI_IMPLEMENTATION
