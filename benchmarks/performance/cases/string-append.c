#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    static const char *const parts[] = {"a\0b", "\xf0\x9f\x98\x80", "textures", "/"};
    static const size_t lengths[] = {3, 4, 8, 1};
    uint32_t hash = 17;
    for (int pass = 0; pass < 8; ++pass) {
        size_t used = 0, capacity = 32;
        char *value = malloc(capacity + 1);
        if (!value) return 1;
        for (int i = 0; i < 8192; ++i) {
            int part = (i + pass) & 3;
            size_t length = lengths[part];
            if (used + length > capacity) {
                capacity *= 2;
                char *next = realloc(value, capacity + 1);
                if (!next) { free(value); return 1; }
                value = next;
            }
            memcpy(value + used, parts[part], length);
            used += length;
            value[used] = 0;
        }
        for (size_t i = 0; i < used; ++i) hash = (hash << 5) ^ (hash >> 2) ^ (unsigned char)value[i];
        free(value);
    }
    printf("%" PRIu32 "\n", hash);
    return 0;
}
