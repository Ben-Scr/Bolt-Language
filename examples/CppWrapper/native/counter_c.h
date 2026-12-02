#pragma once
#include <stdint.h>

#if defined(_WIN32) && defined(BOLT_COUNTER_EXPORTS)
#define BOLT_COUNTER_API __declspec(dllexport)
#elif defined(_WIN32)
#define BOLT_COUNTER_API __declspec(dllimport)
#else
#define BOLT_COUNTER_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct bolt_counter_handle bolt_counter_handle;

/* Returns an owning handle, or NULL if construction failed. */
BOLT_COUNTER_API bolt_counter_handle *bolt_counter_create(int32_t initial);
/* On success, writes the new value and returns 1. On failure, returns 0. */
BOLT_COUNTER_API int32_t bolt_counter_add(bolt_counter_handle *handle, int32_t delta, int32_t *value);
/* Release each successful creation once. NULL is accepted. */
BOLT_COUNTER_API void bolt_counter_destroy(bolt_counter_handle *handle);
BOLT_COUNTER_API uint32_t bolt_counter_live_count(void);

#ifdef __cplusplus
}
#endif
