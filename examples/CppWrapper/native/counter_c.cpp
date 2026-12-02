#include "counter_c.h"
#include "Counter.hpp"

struct bolt_counter_handle {
    explicit bolt_counter_handle(int32_t initial) : counter(initial) {}
    example::Counter counter;
};

bolt_counter_handle *bolt_counter_create(int32_t initial) {
    try {
        return new bolt_counter_handle(initial);
    } catch (...) {
        return nullptr;
    }
}

int32_t bolt_counter_add(bolt_counter_handle *handle, int32_t delta, int32_t *value) {
    if (!handle || !value) return 0;
    try {
        *value = handle->counter.add(delta);
        return 1;
    } catch (...) {
        return 0;
    }
}

void bolt_counter_destroy(bolt_counter_handle *handle) {
    delete handle;
}

uint32_t bolt_counter_live_count(void) {
    return example::Counter::live_count();
}
