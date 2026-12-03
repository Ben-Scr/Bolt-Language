#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *decode(const uint8_t *input, size_t count, int utf8) {
    size_t i = 0;
    while (i < count) {
        unsigned first = input[i++];
        if (first < 128) continue;
        if (!utf8 || first < 194 || first > 244) return NULL;
        unsigned tails = first < 224 ? 1 : first < 240 ? 2 : 3;
        if (count - i < tails) return NULL;
        unsigned second = input[i];
        if ((first == 224 && second < 160) || (first == 237 && second >= 160) ||
            (first == 240 && second < 144) || (first == 244 && second >= 144)) return NULL;
        while (tails--) {
            if ((input[i++] & 192) != 128) return NULL;
        }
    }
    uint8_t *result = malloc(count + 1);
    if (result) {
        memcpy(result, input, count);
        result[count] = 0;
    }
    return result;
}

int main(void) {
    uint8_t source[4097];
    for (size_t i = 0; i < sizeof(source); ++i) source[i] = (uint8_t)(i & 127);
    long long total = 0;
    for (int i = 0; i < 8192; ++i) {
        source[i & 4095] = (uint8_t)((i * 3) & 127);
        uint8_t *ascii = decode(source, sizeof(source), 0);
        uint8_t *utf8 = decode(source, sizeof(source), 1);
        if (!ascii || !utf8) { free(ascii); free(utf8); return 1; }
        total += 2 * sizeof(source) + ascii[17] + utf8[24];
        free(ascii);
        free(utf8);
    }
    printf("%lld\n", total);
    return 0;
}
