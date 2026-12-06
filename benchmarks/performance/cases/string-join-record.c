#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    static uint8_t fragments[64][6144], record[3 * 6144];
    size_t sizes[64];
    uint32_t state = 164973721u;
    for (int i = 0; i < 64; ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        sizes[i] = 1 + (state % 6144u);
        for (size_t j = 0; j < sizes[i]; ++j)
            fragments[i][j] = (j & 31u) ? (uint8_t)(32 + ((j * 11 + i * 7) & 63)) : 0;
    }
    uint32_t hash = 79317u;
    for (int i = 0; i < 1000000; ++i) {
        int a = hash & 63, b = (i * 7) & 63, c = (i * 11 + 3) & 63;
        size_t n = sizes[a] + sizes[b] + sizes[c];
        memcpy(record, fragments[a], sizes[a]);
        memcpy(record + sizes[a], fragments[b], sizes[b]);
        memcpy(record + sizes[a] + sizes[b], fragments[c], sizes[c]);
        if (!(i & 127)) {
            for (size_t j = 0; j < n; ++j)
                hash = (hash << 5) ^ (hash >> 2) ^ record[j];
        } else {
            for (int j = 0; j < 7; ++j)
                hash = (hash << 5) ^ (hash >> 2) ^ record[hash % n];
        }
        hash ^= (uint32_t)n;
    }
    printf("%" PRIu32 "\n", hash);
    return 0;
}
