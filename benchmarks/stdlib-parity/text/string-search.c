#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    static const char block[] = "the quick brown fox jumps over the lazy dog. ";
    static const char *const keys[] = {"key-a-", "key-b-", "key-c-", "dog"};
    enum { block_size = sizeof(block) - 1, repeats = 32 };
    char text[3 * repeats * block_size + 2 * 6 + 1];
    char *end = text;
    for (int group = 0; group < 3; ++group) {
        for (int i = 0; i < repeats; ++i) {
            memcpy(end, block, block_size);
            end += block_size;
        }
        if (group < 2) {
            memcpy(end, keys[group], 6);
            end += 6;
        }
    }
    *end = '\0';

    uint32_t state = 13;
    int64_t total = 0;
    for (int i = 0; i < 750000; ++i) {
        state = state * UINT32_C(1664525) + UINT32_C(1013904223);
        const char *found = strstr(text + (state & 1023), keys[state >> 30]);
        total += found ? found - text : -1;
    }
    printf("%" PRId64 "\n", total);
    return 0;
}
