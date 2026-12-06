#pragma once
#include <stdint.h>

// Script modules may have different generated namespaces and object formats.
// Both AOT backends use this C symbol for the identity of a registry.
#ifdef __cplusplus
extern "C" {
alignas(8) inline uint64_t bolt_ecs_world_counter = 0;
}
#else
_Alignas(8) __attribute__((weak)) uint64_t bolt_ecs_world_counter = 0;
#endif
